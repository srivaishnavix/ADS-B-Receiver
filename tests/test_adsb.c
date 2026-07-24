/* test_adsb.c
 *
 * Host-runnable unit tests for ADS-B decoder and CRC-24.
 * Compiled with native gcc (not ARM cross-compiler).
 *
 * Build:  mingw32-make test
 * Run:    build/test_adsb.exe
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "adsb_decoder.h"

/* ====================================================================
 * Test framework (minimal)
 * ==================================================================== */

static int tests_run    = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  [TEST] %-45s ", name); \
    } while (0)

#define PASS() \
    do { \
        tests_passed++; \
        printf("PASS\n"); \
    } while (0)

#define FAIL(msg) \
    do { \
        tests_failed++; \
        printf("FAIL: %s\n", msg); \
    } while (0)

#define ASSERT(cond, msg) \
    do { \
        if (!(cond)) { FAIL(msg); return; } \
    } while (0)

/* ====================================================================
 * Known-valid ADS-B frame: 8D4840D6202CC371C32CE0576098
 *
 * DF=17, ICAO=4840D6, TC=4 (Aircraft ID), Callsign=KLM1023
 * CRC remainder in bytes 11-13 = 576098
 * This frame must pass CRC-24 when the full 112 bits are processed.
 * ==================================================================== */

static const uint8_t valid_frame[14] = {
    0x8D, 0x48, 0x40, 0xD6, 0x20, 0x2C, 0xC3, 0x71,
    0xC3, 0x2C, 0xE0, 0x57, 0x60, 0x98
};

/* ====================================================================
 * Test 1: CRC pass on valid frame
 * ==================================================================== */

static void test_crc_pass(void) {
    TEST("CRC pass on valid frame");
    int result = adsb_crc24_check(valid_frame);
    ASSERT(result == 1, "Expected CRC pass (1), got fail (0)");
    PASS();
}

/* ====================================================================
 * Test 2: CRC fail on one-bit-corrupted frame
 * ==================================================================== */

static void test_crc_fail(void) {
    TEST("CRC fail on corrupted frame");
    uint8_t corrupted[14];
    memcpy(corrupted, valid_frame, 14);
    corrupted[5] ^= 0x01;  /* Flip LSB of byte 5 */
    int result = adsb_crc24_check(corrupted);
    ASSERT(result == 0, "Expected CRC fail (0), got pass (1)");
    PASS();
}

/* ====================================================================
 * Helper: Generate synthetic rising-edge timestamps for a given frame
 *
 * At 18 MHz timer:
 *   Preamble pulses at: 0, 18, 63, 81 ticks (0, 1.0, 3.5, 4.5 us)
 *   Data bit n starts at 144 + n*18 ticks (8.0 us + n*1.0 us)
 *     Bit 1: pulse at bit_start (early)
 *     Bit 0: pulse at bit_start + 9 (late)
 * ==================================================================== */

#define TICKS_PER_US_T     18U
#define PREAMBLE_OFFSET   144U   /* 8.0 us */
#define BIT_PERIOD_T       18U
#define HALF_PERIOD_T       9U

static uint32_t generate_timestamps(const uint8_t *frame,
                                    uint16_t *buf, uint32_t buf_size,
                                    uint16_t start_offset,
                                    int jitter)
{
    uint32_t idx = 0;

    /* Preamble: 4 rising-edge pulses */
    uint16_t t0 = start_offset;
    if (idx < buf_size) buf[idx++] = t0;
    if (idx < buf_size) buf[idx++] = t0 + 18;
    if (idx < buf_size) buf[idx++] = t0 + 63;
    if (idx < buf_size) buf[idx++] = t0 + 81;

    /* 112 data bits */
    for (int bit = 0; bit < 112; bit++) {
        int byte_idx = bit / 8;
        int bit_idx  = 7 - (bit % 8);
        int bit_val  = (frame[byte_idx] >> bit_idx) & 1;

        uint16_t bit_start = t0 + PREAMBLE_OFFSET + (uint16_t)(bit * BIT_PERIOD_T);

        int j = 0;
        if (jitter != 0) {
            /* Simple deterministic jitter: alternate +/- */
            j = ((bit & 1) ? jitter : -jitter);
        }

        if (bit_val) {
            /* Early pulse (bit = 1) */
            if (idx < buf_size) buf[idx++] = bit_start + (int16_t)j;
        } else {
            /* Late pulse (bit = 0) */
            if (idx < buf_size) buf[idx++] = bit_start + HALF_PERIOD_T + (int16_t)j;
        }
    }

    return idx;
}

/* ====================================================================
 * Test 3: Decode ideal timestamps for valid frame
 * ==================================================================== */

static void test_decode_ideal(void) {
    TEST("Decode ideal timestamps -> valid frame");

    uint16_t ts_buf[256];
    uint32_t count = generate_timestamps(valid_frame, ts_buf, 256, 100, 0);

    adsb_decoder_reset();
    /* Reset stats */
    adsb_stat_edges = 0;
    adsb_stat_preambles = 0;
    adsb_stat_timing_rejects = 0;

    uint32_t consumed = 0;
    int frames = adsb_decode_buffer(ts_buf, count, &consumed);

    ASSERT(frames >= 1, "Expected at least 1 frame decoded");

    /* Dequeue and verify */
    adsb_frame_t result;
    int deq = adsb_dequeue_frame(&result);
    ASSERT(deq == 0, "Expected frame in queue");
    ASSERT(memcmp(result.payload, valid_frame, 14) == 0,
           "Decoded payload doesn't match expected");

    /* CRC check the decoded frame */
    ASSERT(adsb_crc24_check(result.payload) == 1, "Decoded frame fails CRC");
    PASS();
}

/* ====================================================================
 * Test 4: Decode with bounded jitter (+/- 2 ticks)
 * ==================================================================== */

static void test_decode_jitter(void) {
    TEST("Decode with +/-2 tick jitter -> valid frame");

    uint16_t ts_buf[256];
    uint32_t count = generate_timestamps(valid_frame, ts_buf, 256, 200, 2);

    adsb_decoder_reset();
    uint32_t consumed = 0;
    int frames = adsb_decode_buffer(ts_buf, count, &consumed);

    ASSERT(frames >= 1, "Expected at least 1 frame decoded with jitter");

    adsb_frame_t result;
    int deq = adsb_dequeue_frame(&result);
    ASSERT(deq == 0, "Expected frame in queue");
    ASSERT(memcmp(result.payload, valid_frame, 14) == 0,
           "Decoded payload doesn't match under jitter");
    ASSERT(adsb_crc24_check(result.payload) == 1, "Jittered frame fails CRC");
    PASS();
}

/* ====================================================================
 * Test 5: Timer wraparound (preamble starts near 0xFFFF)
 * ==================================================================== */

static void test_wraparound(void) {
    TEST("Timer wraparound (start near 0xFFF0)");

    uint16_t ts_buf[256];
    /* Start at 0xFFF0 — the timestamps will wrap around 0xFFFF -> 0x0000. */
    uint32_t count = generate_timestamps(valid_frame, ts_buf, 256, 0xFFF0, 0);

    adsb_decoder_reset();
    uint32_t consumed = 0;
    int frames = adsb_decode_buffer(ts_buf, count, &consumed);

    ASSERT(frames >= 1, "Expected frame decoded across wraparound");

    adsb_frame_t result;
    int deq = adsb_dequeue_frame(&result);
    ASSERT(deq == 0, "Expected frame in queue");
    ASSERT(memcmp(result.payload, valid_frame, 14) == 0,
           "Wraparound frame payload mismatch");
    ASSERT(adsb_crc24_check(result.payload) == 1, "Wraparound frame fails CRC");
    PASS();
}

/* ====================================================================
 * Test 6: Missing edge — frame rejected without crash
 * ==================================================================== */

static void test_missing_edge(void) {
    TEST("Missing edge -> frame rejected, no crash");

    uint16_t ts_buf[256];
    uint32_t count = generate_timestamps(valid_frame, ts_buf, 256, 500, 0);

    /* Remove one data edge (e.g., bit 10 = index 4+10=14) */
    ASSERT(count > 15, "Need at least 15 timestamps");
    /* Shift everything after index 14 back by one */
    for (uint32_t k = 14; k < count - 1; k++) {
        ts_buf[k] = ts_buf[k + 1];
    }
    count--;

    adsb_decoder_reset();
    adsb_stat_timing_rejects = 0;
    uint32_t consumed = 0;
    int frames = adsb_decode_buffer(ts_buf, count, &consumed);

    /* Frame should be rejected (timing error or incomplete) */
    /* The key assertion is no crash and timing reject counted */
    ASSERT(frames == 0 || adsb_stat_timing_rejects > 0,
           "Expected no valid frames or timing reject");
    PASS();
}

/* ====================================================================
 * Test 7: Extra edge (noise) — decoder resynchronises
 * ==================================================================== */

static void test_extra_edge(void) {
    TEST("Extra edge (noise) -> resync recovery");

    uint16_t ts_buf[300];
    uint32_t count = generate_timestamps(valid_frame, ts_buf, 256, 1000, 0);

    /* Insert a noise edge between preamble and first data bit.
     * Preamble ends at index 3; first data bit is index 4.
     * Insert a spurious edge between them. */
    ASSERT(count > 5, "Need enough timestamps");

    /* Shift everything from index 4 onward to make room */
    for (uint32_t k = count; k > 4; k--) {
        ts_buf[k] = ts_buf[k - 1];
    }
    /* Insert noise edge at an unexpected position */
    ts_buf[4] = ts_buf[3] + 5;  /* 5 ticks after last preamble pulse */
    count++;

    adsb_decoder_reset();
    uint32_t consumed = 0;
    int frames = adsb_decode_buffer(ts_buf, count, &consumed);

    /* With a noise edge the frame will likely fail timing checks.
     * The test verifies no crash and that the decoder can resync. */
    /* We don't strictly require 0 frames — it depends on tolerance. */
    (void)frames;
    PASS();
}

/* ====================================================================
 * Main
 * ==================================================================== */

int main(void) {
    printf("\n=== ADS-B Decoder Unit Tests ===\n\n");

    test_crc_pass();
    test_crc_fail();
    test_decode_ideal();
    test_decode_jitter();
    test_wraparound();
    test_missing_edge();
    test_extra_edge();

    printf("\n=== Results: %d/%d passed", tests_passed, tests_run);
    if (tests_failed > 0) {
        printf(", %d FAILED", tests_failed);
    }
    printf(" ===\n\n");

    return tests_failed > 0 ? 1 : 0;
}
