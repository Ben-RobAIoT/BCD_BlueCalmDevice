/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_SILICON_H_
#define TEST_SILICON_H_

#include "qc_types.h"

/**
 * @brief Tier 1: FICR/UICR Silicon Authenticity & Identity Inspection.
 *
 * Validates PART, VARIANT, PACKAGE, RAM, FLASH, CODEPAGESIZE, CODESIZE,
 * PRODTEST[0..2], DEVICEID[0..1], BLE DEVICEADDR, and UICR registers
 * (PSELRESET[0..1], APPROTECT, REGOUT0, RESETREAS).
 */
void test_silicon_run(qc_context_t *ctx, qc_result_t *res);

/**
 * @brief Populate ctx->device_id_hex early without running full Tier 1.
 */
void test_silicon_read_device_id(qc_context_t *ctx);

#endif /* TEST_SILICON_H_ */
