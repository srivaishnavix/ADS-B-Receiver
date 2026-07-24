#ifndef ADSB_DECODER_H
#define ADSB_DECODER_H

#include <stdint.h>

/*
 * ADS-B Mode S decoder for 112-bit DF17/DF18 extended squitter.
 *
 * Decodes PPM-encoded frames from a buffer of rising-edge timestamps
 * captured at 18 MHz (TIM1_TICK_HZ).  56-bit short squitter (DF11 etc.)
 * is intentionally unsupported.
 *
 * Usage:
 *   1. DMA fills capture_buf[] with rising-edge timestamps.
 *   2. Foreground calls adsb_decode_buffer() to scan for preambles and
 *      decode data bits using a bit-timeline approach.
 *   3. Decoded frames are placed in a ring queue.
 *   4. Foreground calls adsb_dequeue_frame() to get CRC-checked frames
 *      for UART output.
 */

/* ---------- Frame structure ---------- */

#define ADSB_FRAME_BYTES  14    /* 112 bits = 14 bytes */

typedef struct {
    uint8_t  payload[ADSB_FRAME_BYTES];
} adsb_frame_t;

/* ---------- Frame queue ---------- */

#define ADSB_QUEUE_SIZE   8     /* Must be power of 2 */

/* Enqueue a decoded frame.  Returns 0 on success, -1 if queue full. */
int adsb_enqueue_frame(const adsb_frame_t *frame);

/* Dequeue a frame.  Returns 0 on success, -1 if queue empty. */
int adsb_dequeue_frame(adsb_frame_t *out);

/* ---------- Decoder ---------- */

/*
 * Scan a buffer of rising-edge timestamps for ADS-B frames.
 *
 * timestamps: array of uint16_t capture values (from DMA circular buffer).
 * count:      number of valid entries to process.
 * consumed:   output — number of entries consumed (caller advances read pointer).
 *
 * Returns: number of complete frames enqueued (0 or more).
 *
 * The decoder maintains internal state between calls to handle frames
 * that span buffer boundaries.
 */
int adsb_decode_buffer(const uint16_t *timestamps, uint32_t count,
                       uint32_t *consumed);

/* Reset decoder state (e.g. after a long gap or error). */
void adsb_decoder_reset(void);

/* ---------- CRC-24 ---------- */

/*
 * Mode S CRC-24 check.
 *
 * Generator polynomial: x^24 + x^23 + x^22 + ... + x^3 + 1
 * Full 25-bit value: 0x1FFF409
 *
 * msg: pointer to 14-byte (112-bit) message.
 * Returns: 1 if CRC passes (remainder == 0), 0 if CRC fails.
 */
int adsb_crc24_check(const uint8_t *msg);

/* ---------- Statistics counters ---------- */

extern volatile uint32_t adsb_stat_edges;
extern volatile uint32_t adsb_stat_preambles;
extern volatile uint32_t adsb_stat_timing_rejects;
extern volatile uint32_t adsb_stat_crc_pass;
extern volatile uint32_t adsb_stat_crc_fail;

#endif /* ADSB_DECODER_H */
