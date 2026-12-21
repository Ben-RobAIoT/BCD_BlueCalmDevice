/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_COMPUTE_H_
#define TEST_COMPUTE_H_

#include "qc_types.h"

/**
 * @brief Tier 3: Compute, FPU, Memory Integrity & Die Thermal Verification.
 *
 * Tests 64 MHz DWT frequency, FPU matrix multiply & DSP trig stress,
 * 128 KB static SRAM March-C- (6-pass + address uniqueness), internal
 * flash page erase/write/readback CRC32, and NRF_TEMP idle/load delta.
 */
void test_compute_run(qc_context_t *ctx, qc_result_t *res);

#endif /* TEST_COMPUTE_H_ */
