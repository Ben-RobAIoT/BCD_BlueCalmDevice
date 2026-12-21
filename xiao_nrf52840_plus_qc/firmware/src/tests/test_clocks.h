/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_CLOCKS_H_
#define TEST_CLOCKS_H_

#include "qc_types.h"

/**
 * @brief Capture initial boot HFXO/LFXO oscillator state and startup timings.
 *
 * Call once as early as possible in main() before starting BLE or USB heavy init.
 */
void test_clocks_capture_boot(qc_context_t *ctx);

/**
 * @brief Tier 2: HFXO 32 MHz & LFXO 32.768 kHz Startup and Cross-Clock PPM Drift.
 */
void test_clocks_run(qc_context_t *ctx, qc_result_t *res);

#endif /* TEST_CLOCKS_H_ */
