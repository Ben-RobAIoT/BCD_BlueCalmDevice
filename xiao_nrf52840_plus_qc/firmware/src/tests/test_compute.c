/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_compute.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/crc.h>
#include <cmsis_core.h>
#include <math.h>
#include <string.h>

#define RAM_TEST_BYTES          ((size_t)CONFIG_QC_RAM_TEST_SIZE_KB * 1024U)
#define RAM_TEST_WORDS          (RAM_TEST_BYTES / sizeof(uint32_t))
#define FLASH_TEST_PAGE_SIZE    4096U
#define FLASH_CHUNK_SIZE        256U
#define MAT_DIM                 16U
#define MAT_ITERS               40U
#define DSP_SAMPLES             256U
#define DWT_CHECK_RTC_TICKS     3277U  /* ~100 ms at 32.768 kHz */

/* Statically allocated test buffers (ZERO heap usage) */
static uint32_t s_ram_buf[RAM_TEST_WORDS];
static float s_mat_a[MAT_DIM][MAT_DIM];
static float s_mat_b[MAT_DIM][MAT_DIM];
static float s_mat_c[MAT_DIM][MAT_DIM];
static uint8_t s_flash_tx[FLASH_CHUNK_SIZE];
static uint8_t s_flash_rx[FLASH_CHUNK_SIZE];

static int read_die_temp_c(double *out_temp_c)
{
	const struct device *temp_dev = DEVICE_DT_GET_ANY(nordic_nrf_temp);
	struct sensor_value val;

	if (temp_dev == NULL || !device_is_ready(temp_dev)) {
		return -ENODEV;
	}
	int rc = sensor_sample_fetch(temp_dev);

	if (rc != 0) {
		return rc;
	}
	rc = sensor_channel_get(temp_dev, SENSOR_CHAN_DIE_TEMP, &val);
	if (rc != 0) {
		return rc;
	}
	*out_temp_c = (double)val.val1 + ((double)val.val2 / 1000000.0);
	return 0;
}

static double measure_cpu_mhz(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

	uint32_t edge = k_cycle_get_32();

	while (k_cycle_get_32() == edge) {
		/* Align to RTC1 tick edge */
	}
	uint32_t r0 = k_cycle_get_32();
	uint32_t d0 = DWT->CYCCNT;
	uint32_t r_target = r0 + DWT_CHECK_RTC_TICKS;

	while ((int32_t)(k_cycle_get_32() - r_target) < 0) {
		/* Busy wait ~100 ms */
	}
	uint32_t d1 = DWT->CYCCNT;
	uint32_t r1 = k_cycle_get_32();

	uint32_t dr = r1 - r0;
	uint32_t dd = d1 - d0;

	if (dr == 0U) {
		return 0.0;
	}
	return ((double)dd * 32768.0) / ((double)dr * 1000000.0);
}

static void run_fpu_stress(bool *fpu_enabled, uint32_t *cpacr_raw_out,
			   uint32_t *time_us, double *mflops,
			   double *checksum_out)
{
	/* Explicitly activate FP context before benchmark (lazy-FPU stacking) */
#if defined(CONFIG_FPU_SHARING)
	(void)k_float_enable(k_current_get(), 0U);
#endif
	volatile float fp_probe = 1.25f;

	fp_probe = (fp_probe * 2.0f) + 0.5f;
	(void)fp_probe;

	for (size_t i = 0U; i < MAT_DIM; ++i) {
		for (size_t j = 0U; j < MAT_DIM; ++j) {
			s_mat_a[i][j] = (float)((i * 3U + j + 1U) % 17U) * 0.25f;
			s_mat_b[i][j] = (float)((j * 5U + i + 2U) % 13U) * 0.125f;
			s_mat_c[i][j] = 0.0f;
		}
	}

	uint32_t cyc_start = DWT->CYCCNT;
	double dsp_acc = 0.0;

	for (size_t it = 0U; it < MAT_ITERS; ++it) {
		for (size_t i = 0U; i < MAT_DIM; ++i) {
			for (size_t j = 0U; j < MAT_DIM; ++j) {
				float sum = 0.0f;

				for (size_t k = 0U; k < MAT_DIM; ++k) {
					sum += s_mat_a[i][k] * s_mat_b[k][j];
				}
				s_mat_c[i][j] += sum * 0.01f;
			}
		}
	}

	for (size_t n = 0U; n < DSP_SAMPLES; ++n) {
		float theta = (float)n * 0.0245436926f; /* 2*pi/256 */
		float s = sinf(theta);
		float c = cosf(theta);

		dsp_acc += (double)sqrtf(s * s + c * c);
	}

	uint32_t cyc_elapsed = DWT->CYCCNT - cyc_start;

	*time_us = cyc_elapsed / 64U;

	/* Check CP10 & CP11 AFTER active FPU instructions executed.
	 * Without CONFIG_USERSPACE, Zephyr enables CP10/CP11 in privileged-only
	 * mode (0b01 each -> 0x00500000). With userspace/full access they are
	 * 0b11 each (0x00F00000). Accept either for both coprocessors. */
	uint32_t cpacr = SCB->CPACR;
	uint32_t cp10 = (cpacr >> 20) & 0x3U;
	uint32_t cp11 = (cpacr >> 22) & 0x3U;

	*cpacr_raw_out = cpacr;
	*fpu_enabled = ((cp10 == 0x1U || cp10 == 0x3U) &&
			(cp11 == 0x1U || cp11 == 0x3U));

	double mat_sum = 0.0;

	for (size_t i = 0U; i < MAT_DIM; ++i) {
		for (size_t j = 0U; j < MAT_DIM; ++j) {
			mat_sum += (double)s_mat_c[i][j];
		}
	}
	*checksum_out = mat_sum + dsp_acc;

	/* FLOP count: MAT_ITERS * (2*N^3 + 2*N^2) + DSP_SAMPLES * 8 */
	double total_flops = (double)MAT_ITERS *
			     ((2.0 * MAT_DIM * MAT_DIM * MAT_DIM) +
			      (2.0 * MAT_DIM * MAT_DIM)) +
			     ((double)DSP_SAMPLES * 8.0);
	*mflops = (*time_us > 0U) ? (total_flops / (double)(*time_us)) : 0.0;
}

static uint32_t run_ram_march_c(uint32_t *time_ms)
{
	int64_t t0 = k_uptime_get();
	uint32_t errors = 0U;
	const uint32_t pat0 = 0x00000000U;
	const uint32_t pat1 = 0xFFFFFFFFU;

	/* Pass 1: upward write 0 */
	for (size_t i = 0U; i < RAM_TEST_WORDS; ++i) {
		s_ram_buf[i] = pat0;
	}
	/* Pass 2: upward read 0, write 1 */
	for (size_t i = 0U; i < RAM_TEST_WORDS; ++i) {
		if (s_ram_buf[i] != pat0) {
			errors++;
		}
		s_ram_buf[i] = pat1;
	}
	/* Pass 3: upward read 1, write 0 */
	for (size_t i = 0U; i < RAM_TEST_WORDS; ++i) {
		if (s_ram_buf[i] != pat1) {
			errors++;
		}
		s_ram_buf[i] = pat0;
	}
	/* Pass 4: downward read 0, write 1 */
	for (size_t i = RAM_TEST_WORDS; i > 0U; --i) {
		size_t idx = i - 1U;

		if (s_ram_buf[idx] != pat0) {
			errors++;
		}
		s_ram_buf[idx] = pat1;
	}
	/* Pass 5: downward read 1, write 0 */
	for (size_t i = RAM_TEST_WORDS; i > 0U; --i) {
		size_t idx = i - 1U;

		if (s_ram_buf[idx] != pat1) {
			errors++;
		}
		s_ram_buf[idx] = pat0;
	}
	/* Pass 6: downward read 0 */
	for (size_t i = RAM_TEST_WORDS; i > 0U; --i) {
		if (s_ram_buf[i - 1U] != pat0) {
			errors++;
		}
	}

	/* Bonus address-uniqueness hash pass (detects address bus aliasing) */
	for (size_t i = 0U; i < RAM_TEST_WORDS; ++i) {
		uint32_t expected = (uint32_t)(uintptr_t)&s_ram_buf[i] ^ 0xA55AA55AU;

		s_ram_buf[i] = expected;
	}
	for (size_t i = 0U; i < RAM_TEST_WORDS; ++i) {
		uint32_t expected = (uint32_t)(uintptr_t)&s_ram_buf[i] ^ 0xA55AA55AU;

		if (s_ram_buf[i] != expected) {
			errors++;
		}
	}

	*time_ms = (uint32_t)(k_uptime_get() - t0);
	return errors;
}

#if defined(PARTITION_EXISTS) && defined(PARTITION_ID)
#define QC_STORAGE_EXISTS  PARTITION_EXISTS(storage_partition)
#define QC_STORAGE_ID      PARTITION_ID(storage_partition)
#else
#define QC_STORAGE_EXISTS  FIXED_PARTITION_EXISTS(storage_partition)
#define QC_STORAGE_ID      FIXED_PARTITION_ID(storage_partition)
#endif

static bool run_internal_flash_test(uint32_t *crc_out, uint32_t *err_code)
{
#if QC_STORAGE_EXISTS
	const struct flash_area *fa = NULL;
	int rc = flash_area_open(QC_STORAGE_ID, &fa);

	if (rc != 0 || fa == NULL || fa->fa_size < FLASH_TEST_PAGE_SIZE) {
		*err_code = 1U;
		return false;
	}

	off_t off = (off_t)(fa->fa_size - FLASH_TEST_PAGE_SIZE);

	rc = flash_area_erase(fa, off, FLASH_TEST_PAGE_SIZE);
	if (rc != 0) {
		flash_area_close(fa);
		*err_code = 2U;
		return false;
	}

	/* Verify erased state is 0xFF across entire 4 KB page */
	for (size_t pos = 0U; pos < FLASH_TEST_PAGE_SIZE; pos += FLASH_CHUNK_SIZE) {
		rc = flash_area_read(fa, off + (off_t)pos, s_flash_rx, FLASH_CHUNK_SIZE);
		if (rc != 0) {
			flash_area_close(fa);
			*err_code = 3U;
			return false;
		}
		for (size_t j = 0U; j < FLASH_CHUNK_SIZE; ++j) {
			if (s_flash_rx[j] != 0xFFU) {
				flash_area_close(fa);
				*err_code = 4U;
				return false;
			}
		}
	}

	/* Write deterministic PRBS across 4 KB page in 256 B static chunks */
	uint32_t lfsr = 0x5A17C3E9U;
	uint32_t crc_tx = 0U;

	for (size_t pos = 0U; pos < FLASH_TEST_PAGE_SIZE; pos += FLASH_CHUNK_SIZE) {
		for (size_t j = 0U; j < FLASH_CHUNK_SIZE; ++j) {
			lfsr ^= lfsr << 13;
			lfsr ^= lfsr >> 17;
			lfsr ^= lfsr << 5;
			s_flash_tx[j] = (uint8_t)(lfsr & 0xFFU);
		}
		crc_tx = crc32_ieee_update(crc_tx, s_flash_tx, FLASH_CHUNK_SIZE);
		rc = flash_area_write(fa, off + (off_t)pos, s_flash_tx, FLASH_CHUNK_SIZE);
		if (rc != 0) {
			flash_area_close(fa);
			*err_code = 5U;
			return false;
		}
	}

	/* Read back and verify CRC32 */
	uint32_t crc_rx = 0U;

	for (size_t pos = 0U; pos < FLASH_TEST_PAGE_SIZE; pos += FLASH_CHUNK_SIZE) {
		rc = flash_area_read(fa, off + (off_t)pos, s_flash_rx, FLASH_CHUNK_SIZE);
		if (rc != 0) {
			flash_area_close(fa);
			*err_code = 6U;
			return false;
		}
		crc_rx = crc32_ieee_update(crc_rx, s_flash_rx, FLASH_CHUNK_SIZE);
	}

	/* Cleanly erase scratch page afterward */
	(void)flash_area_erase(fa, off, FLASH_TEST_PAGE_SIZE);
	flash_area_close(fa);

	*crc_out = crc_rx;
	if (crc_rx != crc_tx) {
		*err_code = 7U;
		return false;
	}
	*err_code = 0U;
	return true;
#else
	*crc_out = 0U;
	*err_code = 99U;
	return false;
#endif
}

void test_compute_run(qc_context_t *ctx, qc_result_t *res)
{
	ARG_UNUSED(ctx);
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_3_COMPUTE, "Compute, FPU, RAM & Flash");

	double temp_idle_c = 0.0;
	double temp_load_c = 0.0;
	bool temp_idle_ok = (read_die_temp_c(&temp_idle_c) == 0);

	double cpu_mhz = measure_cpu_mhz();

	bool fpu_enabled = false;
	uint32_t fpu_cpacr_raw = 0U;
	uint32_t fpu_time_us = 0U;
	double fpu_mflops = 0.0;
	double fpu_checksum = 0.0;

	run_fpu_stress(&fpu_enabled, &fpu_cpacr_raw, &fpu_time_us,
		       &fpu_mflops, &fpu_checksum);

	uint32_t ram_time_ms = 0U;
	uint32_t ram_errors = run_ram_march_c(&ram_time_ms);

	uint32_t flash_crc = 0U;
	uint32_t flash_err = 0U;
	bool flash_ok = run_internal_flash_test(&flash_crc, &flash_err);

	bool temp_load_ok = (read_die_temp_c(&temp_load_c) == 0);
	double temp_delta_c = (temp_idle_ok && temp_load_ok) ?
			      (temp_load_c - temp_idle_c) : 0.0;

	qc_add_f64(res, "cpu_mhz", cpu_mhz, 3U);
	qc_add_bool(res, "fpu_cpacr_enabled", fpu_enabled);
	qc_add_hex32(res, "fpu_cpacr_raw", fpu_cpacr_raw);
	qc_add_u64(res, "fpu_time_us", fpu_time_us);
	qc_add_f64(res, "fpu_mflops", fpu_mflops, 2U);
	qc_add_f64(res, "fpu_checksum", fpu_checksum, 3U);
	qc_add_u64(res, "ram_size_kb", CONFIG_QC_RAM_TEST_SIZE_KB);
	qc_add_u64(res, "ram_errors", ram_errors);
	qc_add_u64(res, "ram_time_ms", ram_time_ms);
	qc_add_bool(res, "flash_rw_ok", flash_ok);
	qc_add_hex32(res, "flash_crc32", flash_crc);
	qc_add_u64(res, "flash_err_code", flash_err);
	qc_add_bool(res, "temp_sensor_ok", temp_idle_ok && temp_load_ok);
	qc_add_f64(res, "temp_idle_c", temp_idle_c, 2U);
	qc_add_f64(res, "temp_load_c", temp_load_c, 2U);
	qc_add_f64(res, "temp_delta_c", temp_delta_c, 2U);

	if (cpu_mhz < 63.5 || cpu_mhz > 64.5) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: CPU clock outside 64 MHz +/-0.5 MHz");
	} else if (!fpu_enabled) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Cortex-M4F FPU not enabled in SCB->CPACR");
	} else if (ram_errors > 0U) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: SRAM March-C- detected memory bit/address errors");
	} else if (!flash_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Internal flash erase/write/verify error");
	} else if (!temp_idle_ok || temp_idle_c < 10.0 || temp_idle_c > 65.0) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: NRF_TEMP sensor invalid or out of range (10-65 C)");
	} else {
		qc_set_summary(res, "64MHz CPU, FPU, 128KB SRAM March-C-, Flash & TEMP OK");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
