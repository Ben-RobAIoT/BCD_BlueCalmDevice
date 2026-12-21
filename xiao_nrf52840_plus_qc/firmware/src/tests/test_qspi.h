/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_QSPI_H_
#define TEST_QSPI_H_

#include "qc_types.h"

/**
 * @brief Tier 5: External 2MB QSPI NOR Flash (Puya P25Q16H) Validation.
 *
 * Verifies JEDEC ID (0x85 0x60 0x15), 2 MB density, anti-aliasing Quad-mode
 * erase/write/readback CRC32 on start/mid/end sectors, sequential throughput
 * (MB/s read, KB/s write), and Deep Power-Down (0xB9) / Release (0xAB) cycle.
 */
void test_qspi_run(qc_context_t *ctx, qc_result_t *res);

/**
 * @brief Put the P25Q16H QSPI NOR flash into Deep Power-Down (0xB9) via PM.
 */
int test_qspi_suspend_dpd(void);

#endif /* TEST_QSPI_H_ */
