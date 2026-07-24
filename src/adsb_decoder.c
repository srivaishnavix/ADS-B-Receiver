/* adsb_decoder.c
 *
 * ADS-B Mode S decoder — 112-bit DF17/DF18 extended squitter.
 *
 * Decodes PPM-encoded frames from rising-edge timestamp buffers captured
 * at 18 MHz (55.6 ns per tick).  56-bit short squitter is NOT supported.
 *
 * ADS-B 1090 MHz PPM encoding (ICAO Annex 10):
 *   Preamble: 4 pulses at 0, 1.0, 3.5, 4.5 us => ticks 0, 18, 63, 81
 *   Data: 112 bits, each 1 us (18 ticks) wide.
 *     Bit 1: pulse at start of bit window (early)
 *     Bit 0: pulse at start + 0.5 us (late, +9 ticks)
 *   First data bit starts at 8.0 us (tick 144) after preamble start.
 *
 * Timer: 18 MHz, 16-bit counter (ARR=0xFFFF), wraps at 65536 ticks.
 * All timestamp arithmetic uses (uint16_t)(a - b) for safe wraparound.
 *
 * CRC-24 generator polynomial: 0x1FFF409 (25 bits including x^24 term).
 */

#include "adsb_decoder.h"

#ifndef HOST_TEST
#include "rcc_clock.h"
#endif

#include <string.h>

/* ====================================================================
 * Compile-time timing parameters (at 18 MHz = TIM1_TICK_HZ)
 * ==================================================================== */

/* Timer ticks per microsecond */
#define TICKS_PER_US     18U

/* Preamble inter-pulse gaps (rising edge to rising edge):
 *   Gap 0->1:  1.0 us =  18 ticks
 *   Gap 1->2:  2.5 us =  45 ticks
 *   Gap 2->3:  1.0 us =  18 ticks
 */
#define PREAMBLE_GAP_01   18U
#define PREAMBLE_GAP_12   45U
#define PREAMBLE_GAP_23   18U
#define PREAMBLE_TOL       4U    /* +/- tolerance in ticks */

/* Data bit timing */
#define DATA_BIT_PERIOD   18U    /* 1.0 us */
#define DATA_HALF_PERIOD   9U    /* 0.5 us */
#define DATA_BIT_TOL       4U    /* +/- tolerance for matching */

/* Offset from first preamble pulse to first data bit */
#define PREAMBLE_TO_DATA  (8U * TICKS_PER_US)   /* 8.0 us = 144 ticks */

/* Number of data bits in extended squitter */
#define ADSB_BITS         112

/* ====================================================================
 * Statistics counters
 * ==================================================================== */

volatile uint32_t adsb_stat_edges          = 0;
volatile uint32_t adsb_stat_preambles      = 0;
volatile uint32_t adsb_stat_timing_rejects = 0;
volatile uint32_t adsb_stat_crc_pass       = 0;
volatile uint32_t adsb_stat_crc_fail       = 0;

/* ====================================================================
 * Frame queue (lock-free single-producer single-consumer ring buffer)
 * ==================================================================== */

static adsb_frame_t frame_queue[ADSB_QUEUE_SIZE];
static volatile uint32_t fq_head = 0;   /* write position */
static volatile uint32_t fq_tail = 0;   /* read position */

int adsb_enqueue_frame(const adsb_frame_t *frame) {
    uint32_t next = (fq_head + 1) & (ADSB_QUEUE_SIZE - 1);
    if (next == fq_tail) return -1;  /* full */
    memcpy(&frame_queue[fq_head], frame, sizeof(adsb_frame_t));
    fq_head = next;
    return 0;
}

int adsb_dequeue_frame(adsb_frame_t *out) {
    if (fq_tail == fq_head) return -1;  /* empty */
    memcpy(out, &frame_queue[fq_tail], sizeof(adsb_frame_t));
    fq_tail = (fq_tail + 1) & (ADSB_QUEUE_SIZE - 1);
    return 0;
}

/* ====================================================================
 * CRC-24 Mode S
 *
 * Full polynomial: 0x1FFF409 (25 bits).
 * Process the first 88 bits of the 112-bit message.  XOR the full
 * 25-bit polynomial for every asserted bit.  The last 24 bits (bytes
 * 11-13) contain the CRC remainder.  If the message is valid, the
 * remainder after processing all 88 message bits will match the
 * appended CRC, leaving zero.
 * ==================================================================== */

#define ADSB_CRC24_POLY  0x1FFF409U   /* 25-bit polynomial with x^24 term */

int adsb_crc24_check(const uint8_t *msg) {
    uint8_t tmp[ADSB_FRAME_BYTES];
    memcpy(tmp, msg, ADSB_FRAME_BYTES);

    for (int i = 0; i < 88; i++) {
        int byte_i = i / 8;
        int bit_i  = 7 - (i % 8);

        if (tmp[byte_i] & (1U << bit_i)) {
            /* XOR 25 bits of the polynomial starting at position i.
             * j=0 corresponds to the x^24 leading term (clears bit i itself).
             * j=1..24 correspond to x^23 down to x^0. */
            for (int j = 0; j < 25; j++) {
                if (ADSB_CRC24_POLY & (1U << (24 - j))) {
                    int pos = i + j;
                    tmp[pos / 8] ^= (1U << (7 - (pos % 8)));
                }
            }
        }
    }

    return (tmp[11] == 0 && tmp[12] == 0 && tmp[13] == 0) ? 1 : 0;
}

/* ====================================================================
 * PPM Decoder — bit-timeline approach
 *
 * Scans a buffer of rising-edge timestamps for preamble patterns,
 * then decodes 112 data bits using expected pulse positions.
 * ==================================================================== */

/* Internal decoder state */
typedef enum {
    DEC_SEARCHING,    /* Looking for preamble */
    DEC_DATA          /* Collecting data bits */
} decoder_state_t;

static decoder_state_t dec_state = DEC_SEARCHING;
static uint16_t        dec_frame_start = 0;   /* Timestamp of first preamble pulse */
static int             dec_bit_count   = 0;
static adsb_frame_t    dec_frame;

void adsb_decoder_reset(void) {
    dec_state     = DEC_SEARCHING;
    dec_bit_count = 0;
}

/* Check if value is within tolerance of target (16-bit modular). */
static int near(uint16_t val, uint16_t target, uint16_t tol) {
    uint16_t diff = val - target;   /* modular subtraction */
    /* diff is the unsigned distance; check both directions */
    return (diff <= tol) || (diff >= (uint16_t)(0U - tol));
}

int adsb_decode_buffer(const uint16_t *ts, uint32_t count,
                       uint32_t *consumed)
{
    int frames_found = 0;
    uint32_t i = 0;

    while (i < count) {
        adsb_stat_edges++;

        if (dec_state == DEC_SEARCHING) {
            /* Need at least 4 consecutive edges to check a preamble.
             * Check if the last 4 edges (including current) form a valid preamble. */
            if (i >= 3) {
                uint16_t t0 = ts[i - 3];
                uint16_t t1 = ts[i - 2];
                uint16_t t2 = ts[i - 1];
                uint16_t t3 = ts[i];

                uint16_t g01 = t1 - t0;
                uint16_t g12 = t2 - t1;
                uint16_t g23 = t3 - t2;

                if (near(g01, PREAMBLE_GAP_01, PREAMBLE_TOL) &&
                    near(g12, PREAMBLE_GAP_12, PREAMBLE_TOL) &&
                    near(g23, PREAMBLE_GAP_23, PREAMBLE_TOL))
                {
                    /* Preamble detected! */
                    adsb_stat_preambles++;
                    dec_state = DEC_DATA;
                    dec_frame_start = t0;
                    dec_bit_count = 0;
                    memset(dec_frame.payload, 0, ADSB_FRAME_BYTES);
                    i++;
                    continue;
                }
            }
            i++;
            continue;
        }

        /* DEC_DATA: expecting 112 rising edges, one per data bit. */
        if (dec_state == DEC_DATA) {
            /* Expected timestamp for bit n:
             *   early (bit=1): frame_start + 144 + n*18
             *   late  (bit=0): frame_start + 144 + n*18 + 9
             *
             * We search for the next bit position that this edge could match. */
            uint16_t current_ts = ts[i];
            int matched = 0;

            while (dec_bit_count < ADSB_BITS) {
                uint16_t expected_early = dec_frame_start
                    + (uint16_t)(PREAMBLE_TO_DATA + (uint16_t)(dec_bit_count * DATA_BIT_PERIOD));
                uint16_t expected_late = expected_early + DATA_HALF_PERIOD;

                /* Check early (bit = 1) */
                if (near(current_ts, expected_early, DATA_BIT_TOL)) {
                    /* Bit = 1 */
                    int byte_idx = dec_bit_count / 8;
                    int bit_idx  = 7 - (dec_bit_count % 8);
                    dec_frame.payload[byte_idx] |= (1U << bit_idx);
                    dec_bit_count++;
                    matched = 1;
                    break;
                }

                /* Check late (bit = 0) */
                if (near(current_ts, expected_late, DATA_BIT_TOL)) {
                    /* Bit = 0 (payload already zeroed) */
                    dec_bit_count++;
                    matched = 1;
                    break;
                }

                /* This edge doesn't match the current bit position.
                 * Check if the edge is beyond the late window — if so,
                 * skip this bit (assume it was missed) and try the next.
                 * But only allow a limited number of skips before giving up. */
                uint16_t beyond = (uint16_t)(current_ts - expected_late);
                if (beyond <= DATA_BIT_TOL) {
                    /* Still within tolerance of late — shouldn't get here
                     * because near() would have caught it.  Break to avoid
                     * infinite loop. */
                    break;
                }

                /* If the edge is well past the expected late position for
                 * this bit, the bit's pulse was probably missed.  However,
                 * for robust decoding we can't just skip indefinitely.
                 * If the edge is before the next bit's window, it's a
                 * timing violation — give up on this frame. */
                if (beyond > (DATA_BIT_PERIOD + DATA_BIT_TOL)) {
                    /* Edge is more than one full bit period past — might
                     * match a future bit.  Skip this bit (treat as missed). */
                    /* But we only allow this if the edge is roughly aligned
                     * to a future bit.  For simplicity, abandon the frame
                     * if we can't match within the current bit. */
                    adsb_stat_timing_rejects++;
                    dec_state = DEC_SEARCHING;
                    matched = 0;
                    break;
                } else {
                    /* Edge is between expected_late and next bit — timing
                     * violation, abandon frame. */
                    adsb_stat_timing_rejects++;
                    dec_state = DEC_SEARCHING;
                    matched = 0;
                    break;
                }
            }

            /* Check if we completed all 112 bits */
            if (dec_bit_count >= ADSB_BITS) {
                /* Frame complete — enqueue for CRC check in foreground */
                adsb_enqueue_frame(&dec_frame);
                frames_found++;
                dec_state = DEC_SEARCHING;
            }

            if (!matched && dec_state == DEC_SEARCHING) {
                /* Don't advance i — the current edge might be the start
                 * of a new preamble.  But we need to keep going. */
                i++;
                continue;
            }

            i++;
            continue;
        }

        i++;
    }

    /* Report how many timestamps were consumed.
     * Keep the last 3 edges in case they're part of a preamble that
     * spans buffer boundaries. */
    if (count > 3 && dec_state == DEC_SEARCHING) {
        *consumed = count - 3;
    } else if (dec_state == DEC_DATA) {
        /* In the middle of decoding — consume up to current position,
         * but we need to re-scan from the preamble start if it spans
         * boundaries.  For simplicity, consume everything processed. */
        *consumed = i;
    } else {
        *consumed = (count > 3) ? (count - 3) : 0;
    }

    return frames_found;
}
