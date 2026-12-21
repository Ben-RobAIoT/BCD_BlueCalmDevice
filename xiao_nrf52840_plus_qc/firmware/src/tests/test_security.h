/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_SECURITY_H_
#define TEST_SECURITY_H_

#include "qc_types.h"

/**
 * @brief Tier 4: CryptoCell-310 Hardware Cryptography & TRNG Entropy Verification.
 *
 * Runs official RFC 3610 AES-128-CCM KAT + 1 KB throughput timing,
 * FIPS 180-4 SHA-256 KAT (3 vectors) + 4 KB timing, and 1 KB HW TRNG
 * Shannon Entropy, NIST SP 800-22 Monobit test, and repeat-block check.
 */
void test_security_run(qc_context_t *ctx, qc_result_t *res);

#endif /* TEST_SECURITY_H_ */
