/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_clocks.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <soc.h>
#include <hal/nrf_clock.h>
#include <cmsis_core.h>

#define CLOCK_MEASURE_RTC_TICKS     16384U    /* Exactly 500.000 ms at 32.768 kHz */
#define CLOCK_EXPECTED_DWT_CYCLES   32000000.0 /* 64 MHz * 0.5 s */
#define CLOCK_MAX_DRIFT_PPM         100.0
#define CLOCK_WARN_DRIFT_PPM        50.0
#define CLOCK_HFXO_TIMEOUT_US       50000U
#define CLOCK_LFXO_TIMEOUT_MS       2000U

static void dwt_enable(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0U;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void test_clocks_capture_boot(qc_context_t *ctx)
{
	dwt_enable();

	uint32_t hf_stat = NRF_CLOCK->HFCLKSTAT;
	uint32_t lf_stat = NRF_CLOCK->LFCLKSTAT;

	ctx->hfxo_was_running_at_boot =
		((hf_stat & CLOCK_HFCLKSTAT_STATE_Msk) != 0U) &&
		(((hf_stat & CLOCK_HFCLKSTAT_SRC_Msk) >> CLOCK_HFCLKSTAT_SRC_Pos) ==
		 CLOCK_HFCLKSTAT_SRC_Xtal);

	ctx->lfxo_was_running_at_boot =
		((lf_stat & CLOCK_LFCLKSTAT_STATE_Msk) != 0U) &&
		(((lf_stat & CLOCK_LFCLKSTAT_SRC_Msk) >> CLOCK_LFCLKSTAT_SRC_Pos) ==
		 CLOCK_LFCLKSTAT_SRC_Xtal);

	/* Measure cold HFXO startup if not already running */
	if (!ctx->hfxo_was_running_at_boot) {
		NRF_CLOCK->EVENTS_HFCLKSTARTED = 0U;
		uint32_t cyc_start = DWT->CYCCNT;

		NRF_CLOCK->TASKS_HFCLKSTART = 1U;
		while (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0U) {
			uint32_t elapsed_us = (DWT->CYCCNT - cyc_start) / 64U;

			if (elapsed_us > CLOCK_HFXO_TIMEOUT_US) {
				break;
			}
		}
		ctx->boot_hfxo_start_us = (DWT->CYCCNT - cyc_start) / 64U;
	} else {
		ctx->boot_hfxo_start_us = 0U;
	}

	/* Measure LFXO startup if not already running */
	if (!ctx->lfxo_was_running_at_boot) {
		NRF_CLOCK->LFCLKSRC = (CLOCK_LFCLKSRC_SRC_Xtal << CLOCK_LFCLKSRC_SRC_Pos);
		NRF_CLOCK->EVENTS_LFCLKSTARTED = 0U;
		int64_t t_start = k_uptime_get();

		NRF_CLOCK->TASKS_LFCLKSTART = 1U;
		while (NRF_CLOCK->EVENTS_LFCLKSTARTED == 0U) {
			if ((k_uptime_get() - t_start) > CLOCK_LFXO_TIMEOUT_MS) {
				break;
			}
			k_busy_wait(100U);
		}
		ctx->boot_lfxo_start_ms = (uint32_t)(k_uptime_get() - t_start);
	} else {
		ctx->boot_lfxo_start_ms = 0U;
	}
}

void test_clocks_run(qc_context_t *ctx, qc_result_t *res)
{
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_2_CLOCKS, "Clocks & Crystal PPM Drift");
	dwt_enable();

	/* Ensure HFXO is explicitly running for accurate cross-clock check */
	uint32_t hf_stat = NRF_CLOCK->HFCLKSTAT;
	bool hfxo_active = ((hf_stat & CLOCK_HFCLKSTAT_STATE_Msk) != 0U) &&
			   (((hf_stat & CLOCK_HFCLKSTAT_SRC_Msk) >> CLOCK_HFCLKSTAT_SRC_Pos) ==
			    CLOCK_HFCLKSTAT_SRC_Xtal);
	uint32_t hfxo_meas_us = ctx->boot_hfxo_start_us;

	if (!hfxo_active) {
		NRF_CLOCK->EVENTS_HFCLKSTARTED = 0U;
		uint32_t c_start = DWT->CYCCNT;

		NRF_CLOCK->TASKS_HFCLKSTART = 1U;
		while (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0U) {
			if (((DWT->CYCCNT - c_start) / 64U) > CLOCK_HFXO_TIMEOUT_US) {
				break;
			}
		}
		hfxo_meas_us = (DWT->CYCCNT - c_start) / 64U;
		hf_stat = NRF_CLOCK->HFCLKSTAT;
		hfxo_active = ((hf_stat & CLOCK_HFCLKSTAT_STATE_Msk) != 0U) &&
			      (((hf_stat & CLOCK_HFCLKSTAT_SRC_Msk) >> CLOCK_HFCLKSTAT_SRC_Pos) ==
			       CLOCK_HFCLKSTAT_SRC_Xtal);
	}

	uint32_t lf_stat = NRF_CLOCK->LFCLKSTAT;
	uint32_t lf_src = (lf_stat & CLOCK_LFCLKSTAT_SRC_Msk) >> CLOCK_LFCLKSTAT_SRC_Pos;
	bool lf_running = (lf_stat & CLOCK_LFCLKSTAT_STATE_Msk) != 0U;
	bool lfxo_active = lf_running && (lf_src == CLOCK_LFCLKSTAT_SRC_Xtal);
	const char *lf_src_str = "UNKNOWN";

	if (lf_src == CLOCK_LFCLKSTAT_SRC_RC) {
		lf_src_str = "RC";
	} else if (lf_src == CLOCK_LFCLKSTAT_SRC_Xtal) {
		lf_src_str = "XTAL";
	} else if (lf_src == CLOCK_LFCLKSTAT_SRC_Synth) {
		lf_src_str = "SYNTH";
	}

	const char *hf_src_str =
		(((hf_stat & CLOCK_HFCLKSTAT_SRC_Msk) >> CLOCK_HFCLKSTAT_SRC_Pos) ==
		 CLOCK_HFCLKSTAT_SRC_Xtal) ? "XTAL" : "RC";

	/* Non-disruptive 500 ms cross-clock measurement (RTC1 LFXO vs DWT HFXO) */
	uint32_t rtc_edge = k_cycle_get_32();

	while (k_cycle_get_32() == rtc_edge) {
		/* Align precisely to RTC1 tick rising edge */
	}
	uint32_t rtc_start = k_cycle_get_32();
	uint32_t dwt_start = DWT->CYCCNT;
	uint32_t rtc_target = rtc_start + CLOCK_MEASURE_RTC_TICKS;

	while ((int32_t)(k_cycle_get_32() - rtc_target) < 0) {
		/* Wait exactly 16384 RTC ticks (500 ms nominal) without disturbing USB */
	}
	uint32_t dwt_end = DWT->CYCCNT;
	uint32_t rtc_end = k_cycle_get_32();

	uint32_t delta_rtc = rtc_end - rtc_start;
	uint32_t delta_dwt = dwt_end - dwt_start;

	/* Normalize in case scheduling introduced an extra RTC tick */
	double expected_dwt = ((double)delta_rtc / 32768.0) * 64000000.0;
	double drift_ppm = (expected_dwt > 0.0) ?
			   (((double)delta_dwt - expected_dwt) / expected_dwt) * 1000000.0 :
			   9999.0;
	double abs_drift = (drift_ppm < 0.0) ? -drift_ppm : drift_ppm;

	qc_add_str(res, "hfxo_src", hf_src_str);
	qc_add_bool(res, "hfxo_running", hfxo_active);
	qc_add_bool(res, "hfxo_boot_running", ctx->hfxo_was_running_at_boot);
	qc_add_u64(res, "hfxo_start_us", hfxo_meas_us);
	qc_add_str(res, "lfxo_src", lf_src_str);
	qc_add_bool(res, "lfxo_running", lf_running);
	qc_add_bool(res, "lfxo_boot_running", ctx->lfxo_was_running_at_boot);
	qc_add_u64(res, "lfxo_start_ms", ctx->boot_lfxo_start_ms);
	qc_add_u64(res, "rtc_ticks_measured", delta_rtc);
	qc_add_u64(res, "dwt_cycles_measured", delta_dwt);
	qc_add_f64(res, "cross_clock_drift_ppm", drift_ppm, 2U);
	qc_add_hex32(res, "hfclkstat_raw", hf_stat);
	qc_add_hex32(res, "lfclkstat_raw", lf_stat);

	if (!hfxo_active) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: 32 MHz HFXO crystal failed to start");
	} else if (!lfxo_active) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: 32.768 kHz LFXO crystal not active (check soldering/RC fallback)");
	} else if (abs_drift > CLOCK_MAX_DRIFT_PPM) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Cross-clock PPM drift exceeds +/-100 ppm limit");
	} else if (abs_drift > CLOCK_WARN_DRIFT_PPM) {
		qc_status_escalate(&res->status, QC_WARN);
		qc_set_summary(res, "WARN: Cross-clock drift between 50 and 100 ppm");
	} else {
		qc_set_summary(res, "HFXO & LFXO crystal locked within datasheet PPM tolerance");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
