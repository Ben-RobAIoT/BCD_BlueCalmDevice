/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_qspi.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/pm/device.h>
#include <zephyr/sys/crc.h>
#include <cmsis_core.h>
#include <string.h>

#define QSPI_EXPECTED_SIZE_BYTES    2097152ULL  /* 2 MB = 16 Mbit */
#define QSPI_SECTOR_BYTES           4096U
#define QSPI_BENCH_SECTORS          16U         /* 64 KB sequential read bench */
#define QSPI_EXPECTED_JEDEC_0       0x85U       /* Puya Semiconductor */
#define QSPI_EXPECTED_JEDEC_1       0x60U       /* P25Q series */
#define QSPI_EXPECTED_JEDEC_2       0x15U       /* 16 Mbit (2 MB) */

static const uint32_t s_test_offsets[3] = {
	0x000000U,  /* Start sector */
	0x100000U,  /* Mid sector (1 MB boundary) */
	0x1FF000U,  /* End sector (last 4 KB) */
};

static const uint32_t s_test_seeds[3] = {
	0x13579BDFU,
	0x2468ACE0U,
	0xDEADBEEFU,
};

/* Statically allocated 4-byte-aligned DMA buffers (zero heap) */
static uint8_t s_qspi_tx[QSPI_SECTOR_BYTES] __aligned(4);
static uint8_t s_qspi_rx[QSPI_SECTOR_BYTES] __aligned(4);

static void fill_prbs_sector(uint8_t *buf, size_t len, uint32_t seed,
			     uint32_t offset)
{
	uint32_t state = seed ^ offset ^ 0xA5A55A5AU;

	for (size_t i = 0U; i < len; ++i) {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		buf[i] = (uint8_t)(state & 0xFFU);
	}
}

int test_qspi_suspend_dpd(void)
{
	const struct device *qspi_dev = DEVICE_DT_GET(DT_NODELABEL(p25q16h));

	if (!device_is_ready(qspi_dev)) {
		return -ENODEV;
	}
	return pm_device_action_run(qspi_dev, PM_DEVICE_ACTION_SUSPEND);
}

void test_qspi_run(qc_context_t *ctx, qc_result_t *res)
{
	ARG_UNUSED(ctx);
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_5_QSPI, "QSPI NOR Flash (P25Q16H)");

	const struct device *qspi_dev = DEVICE_DT_GET(DT_NODELABEL(p25q16h));

	if (!device_is_ready(qspi_dev)) {
		qc_add_bool(res, "qspi_ready", false);
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: P25Q16H QSPI device not ready (check JEDEC/soldering)");
		res->duration_ms = (uint32_t)(k_uptime_get() - t0);
		return;
	}

	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

	/* Ensure flash is awake before querying JEDEC ID */
	(void)pm_device_action_run(qspi_dev, PM_DEVICE_ACTION_RESUME);

	uint8_t jedec[3] = { 0U, 0U, 0U };
	int rc = flash_read_jedec_id(qspi_dev, jedec);
	bool jedec_ok = (rc == 0) &&
			(jedec[0] == QSPI_EXPECTED_JEDEC_0) &&
			(jedec[1] == QSPI_EXPECTED_JEDEC_1) &&
			(jedec[2] == QSPI_EXPECTED_JEDEC_2);

	char jedec_str[16];

	(void)snprintf(jedec_str, sizeof(jedec_str), "%02X %02X %02X",
		       jedec[0], jedec[1], jedec[2]);

	uint64_t flash_size = 0ULL;
	int size_rc = flash_get_size(qspi_dev, &flash_size);
	bool size_ok = (size_rc == 0) && (flash_size == QSPI_EXPECTED_SIZE_BYTES);

	/*
	 * Anti-aliasing test: write ALL THREE sectors (start/mid/end) with
	 * unique address-seeded PRBS patterns BEFORE reading any of them back.
	 * Counterfeit smaller flash chips that wrap addresses will fail CRC.
	 */
	uint32_t expected_crc[3] = { 0U, 0U, 0U };
	bool sector_ok[3] = { false, false, false };
	uint32_t total_write_us = 0U;

	for (size_t s = 0U; s < 3U; ++s) {
		fill_prbs_sector(s_qspi_tx, QSPI_SECTOR_BYTES,
				 s_test_seeds[s], s_test_offsets[s]);
		expected_crc[s] = crc32_ieee(s_qspi_tx, QSPI_SECTOR_BYTES);

		if (flash_erase(qspi_dev, (off_t)s_test_offsets[s],
				QSPI_SECTOR_BYTES) != 0) {
			continue;
		}
		uint32_t c0 = DWT->CYCCNT;

		rc = flash_write(qspi_dev, (off_t)s_test_offsets[s],
				 s_qspi_tx, QSPI_SECTOR_BYTES);
		uint32_t c1 = DWT->CYCCNT;

		total_write_us += (c1 - c0) / 64U;
		if (rc != 0) {
			expected_crc[s] = 0U;
		}
	}

	uint32_t actual_crc[3] = { 0U, 0U, 0U };

	for (size_t s = 0U; s < 3U; ++s) {
		fill_prbs_sector(s_qspi_tx, QSPI_SECTOR_BYTES,
				 s_test_seeds[s], s_test_offsets[s]);
		memset(s_qspi_rx, 0, sizeof(s_qspi_rx));
		rc = flash_read(qspi_dev, (off_t)s_test_offsets[s],
				s_qspi_rx, QSPI_SECTOR_BYTES);
		if (rc == 0) {
			actual_crc[s] = crc32_ieee(s_qspi_rx, QSPI_SECTOR_BYTES);
			sector_ok[s] = (expected_crc[s] != 0U) &&
				       (actual_crc[s] == expected_crc[s]) &&
				       (memcmp(s_qspi_rx, s_qspi_tx,
					       QSPI_SECTOR_BYTES) == 0);
		}
	}

	/* Sequential 64 KB Quad-mode read throughput benchmark */
	uint32_t rd_start = DWT->CYCCNT;
	bool bench_ok = true;

	for (uint32_t blk = 0U; blk < QSPI_BENCH_SECTORS; ++blk) {
		if (flash_read(qspi_dev, (off_t)(blk * QSPI_SECTOR_BYTES),
			       s_qspi_rx, QSPI_SECTOR_BYTES) != 0) {
			bench_ok = false;
			break;
		}
	}
	uint32_t rd_us = (DWT->CYCCNT - rd_start) / 64U;
	double read_mbps = (bench_ok && rd_us > 0U) ?
		((double)(QSPI_BENCH_SECTORS * QSPI_SECTOR_BYTES) / (double)rd_us) :
		0.0;
	double write_kbps = (total_write_us > 0U) ?
		(((double)(3U * QSPI_SECTOR_BYTES) / 1024.0) /
		 ((double)total_write_us / 1000000.0)) :
		0.0;

	/* Cleanly erase the 3 scratch sectors */
	for (size_t s = 0U; s < 3U; ++s) {
		(void)flash_erase(qspi_dev, (off_t)s_test_offsets[s],
				  QSPI_SECTOR_BYTES);
	}

	/* Deep Power-Down (0xB9) and Wakeup (0xAB) cycle verification */
	int dpd_susp_rc = pm_device_action_run(qspi_dev, PM_DEVICE_ACTION_SUSPEND);

	k_sleep(K_MSEC(2));
	int dpd_res_rc = pm_device_action_run(qspi_dev, PM_DEVICE_ACTION_RESUME);
	uint8_t jedec_after[3] = { 0U, 0U, 0U };
	int rdid_after_rc = flash_read_jedec_id(qspi_dev, jedec_after);
	bool dpd_ok = (dpd_susp_rc == 0) && (dpd_res_rc == 0) &&
		      (rdid_after_rc == 0) &&
		      (memcmp(jedec_after, jedec, 3U) == 0);

	qc_add_bool(res, "qspi_ready", true);
	qc_add_str(res, "jedec_id", jedec_str);
	qc_add_bool(res, "jedec_match", jedec_ok);
	qc_add_u64(res, "flash_size_bytes", flash_size);
	qc_add_bool(res, "sector_start_ok", sector_ok[0]);
	qc_add_bool(res, "sector_mid_ok", sector_ok[1]);
	qc_add_bool(res, "sector_end_ok", sector_ok[2]);
	qc_add_hex32(res, "crc_start", actual_crc[0]);
	qc_add_hex32(res, "crc_mid", actual_crc[1]);
	qc_add_hex32(res, "crc_end", actual_crc[2]);
	qc_add_f64(res, "read_mbps", read_mbps, 2U);
	qc_add_f64(res, "write_kbps", write_kbps, 1U);
	qc_add_bool(res, "dpd_cycle_ok", dpd_ok);

	if (!jedec_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: QSPI JEDEC ID mismatch (expected 85 60 15 P25Q16H)");
	} else if (!size_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: QSPI capacity mismatch (expected 2 MB)");
	} else if (!sector_ok[0] || !sector_ok[1] || !sector_ok[2]) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: QSPI start/mid/end CRC32 anti-aliasing check failed");
	} else if (!dpd_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: QSPI Deep Power-Down (0xB9/0xAB) cycle failed");
	} else {
		qc_set_summary(res, "P25Q16H JEDEC OK, Quad R/W CRC32 & DPD cycle PASSED");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
