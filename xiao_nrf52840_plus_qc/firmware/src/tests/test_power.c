/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_power.h"

#include "test_io_matrix.h"
#include "test_qspi.h"
#include "test_rf_ble.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/pm/device.h>
#include <zephyr/sys/poweroff.h>
#include <hal/nrf_gpio.h>
#include <soc.h>

#define VBAT_AVG_SAMPLES            16U
#define VBAT_DIV_NUMERATOR          1510  /* (1000k + 510k) */
#define VBAT_DIV_DENOMINATOR        510   /* 510k */
#define WAKE_PIN_D0                 2U    /* P0.02 (D0) active-low wake */

static int32_t measure_vbat_mv(bool *adc_ok_out)
{
	const struct gpio_dt_spec bat_en =
		GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), bat_en_gpios);
	const struct adc_dt_spec vbat_adc =
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 6); /* idx 6 -> AIN7 */

	if (!gpio_is_ready_dt(&bat_en) || !adc_is_ready_dt(&vbat_adc)) {
		*adc_ok_out = false;
		return -1;
	}

	if (adc_channel_setup_dt(&vbat_adc) != 0) {
		*adc_ok_out = false;
		return -1;
	}

	/* Assert READ_BAT_ENABLE (P0.14 active-low) and allow divider to settle */
	(void)gpio_pin_configure_dt(&bat_en, GPIO_OUTPUT_ACTIVE);
	k_sleep(K_MSEC(5));

	int16_t raw = 0;
	struct adc_sequence seq = {
		.buffer = &raw,
		.buffer_size = sizeof(raw),
	};
	(void)adc_sequence_init_dt(&vbat_adc, &seq);

	int32_t sum_mv = 0;
	int valid = 0;

	for (uint32_t i = 0U; i < VBAT_AVG_SAMPLES; ++i) {
		raw = 0;
		if (adc_read_dt(&vbat_adc, &seq) == 0) {
			int32_t mv = raw;

			if (adc_raw_to_millivolts_dt(&vbat_adc, &mv) == 0) {
				sum_mv += mv;
				valid++;
			}
		}
	}

	/* Disconnect P0.14 immediately to eliminate divider quiescent leakage */
	(void)gpio_pin_configure(bat_en.port, bat_en.pin, GPIO_DISCONNECTED);

	if (valid == 0) {
		*adc_ok_out = false;
		return -1;
	}

	*adc_ok_out = true;
	int32_t vadc_mv = sum_mv / valid;

	return (vadc_mv * VBAT_DIV_NUMERATOR) / VBAT_DIV_DENOMINATOR;
}

void test_power_enter_system_off(void)
{
	const struct gpio_dt_spec bat_en =
		GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), bat_en_gpios);
	const struct gpio_dt_spec ichg =
		GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), chg_ichg_gpios);

	/* Stop BLE radio */
	test_rf_ble_stop_adv();

	/* Put external QSPI P25Q16H into Deep Power-Down (0xB9) */
	(void)test_qspi_suspend_dpd();

	/* Turn off RGB LEDs and disconnect battery divider / charge-current pin */
	test_io_matrix_leds_off();
	if (gpio_is_ready_dt(&bat_en)) {
		(void)gpio_pin_configure(bat_en.port, bat_en.pin, GPIO_DISCONNECTED);
	}
	if (gpio_is_ready_dt(&ichg)) {
		(void)gpio_pin_configure(ichg.port, ichg.pin, GPIO_DISCONNECTED);
	}

	/* Configure D0 (P0.02) pull-up with active-low SENSE wake trigger */
	nrf_gpio_cfg_sense_input(WAKE_PIN_D0,
				 NRF_GPIO_PIN_PULLUP,
				 NRF_GPIO_PIN_SENSE_LOW);

	k_sleep(K_MSEC(50));
	sys_poweroff();
}

void test_power_run(qc_context_t *ctx, qc_result_t *res)
{
	ARG_UNUSED(ctx);
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_8_POWER, "Power, Regulators, VBAT & Sleep");

	/* 1. Verify internal DC-DC converters */
	const bool dcdc_reg1 = (NRF_POWER->DCDCEN == 1U);
	const bool dcdc_reg0 = (NRF_POWER->DCDCEN0 == 1U);
	const uint32_t mainregstat = NRF_POWER->MAINREGSTATUS;

	/* 2. Measure VBAT via P0.14 enable + P0.31 (AIN7) */
	bool vbat_adc_ok = false;
	int32_t vbat_mv = measure_vbat_mv(&vbat_adc_ok);

	/* 3. Read BQ25101 charge status on P0.17 (active-low open-drain) */
	const struct gpio_dt_spec chg_stat =
		GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), chg_stat_gpios);
	int chg_raw = -1;
	bool is_charging = false;

	if (gpio_is_ready_dt(&chg_stat)) {
		(void)gpio_pin_configure_dt(&chg_stat, GPIO_INPUT | GPIO_PULL_UP);
		k_busy_wait(100U);
		chg_raw = gpio_pin_get_dt(&chg_stat);
		is_charging = (chg_raw == 1); /* Active-low: DT logical 1 = charging */
	}

	/* 4. Verify P0.13 charge current switch toggle (LOW=100mA, Hi-Z=50mA) */
	const struct gpio_dt_spec ichg =
		GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), chg_ichg_gpios);
	bool ichg_toggle_ok = false;

	if (gpio_is_ready_dt(&ichg)) {
		int rc1 = gpio_pin_configure_dt(&ichg, GPIO_OUTPUT_ACTIVE); /* 100 mA */

		k_busy_wait(200U);
		int rc2 = gpio_pin_configure(ichg.port, ichg.pin,
					     GPIO_DISCONNECTED); /* Hi-Z = 50 mA */
		ichg_toggle_ok = (rc1 == 0) && (rc2 == 0);
	}

	/* 5. Verify QSPI DPD readiness for <= 5 uA System OFF sleep */
	const struct device *qspi_dev = DEVICE_DT_GET(DT_NODELABEL(p25q16h));
	bool dpd_ready = false;

	if (device_is_ready(qspi_dev)) {
		if (pm_device_action_run(qspi_dev, PM_DEVICE_ACTION_SUSPEND) == 0) {
			k_sleep(K_MSEC(2));
			dpd_ready = (pm_device_action_run(qspi_dev,
							  PM_DEVICE_ACTION_RESUME) == 0);
		}
	}

	qc_add_bool(res, "dcdc_reg1_enabled", dcdc_reg1);
	qc_add_bool(res, "dcdc_reg0_hv_enabled", dcdc_reg0);
	qc_add_str(res, "main_reg_mode", (mainregstat == 1U) ? "HIGH_VOLTAGE" : "NORMAL");
	qc_add_bool(res, "vbat_adc_ok", vbat_adc_ok);
	qc_add_i64(res, "vbat_mv", vbat_mv);
	qc_add_bool(res, "bq25101_charging", is_charging);
	qc_add_bool(res, "ichg_switch_ok", ichg_toggle_ok);
	qc_add_bool(res, "qspi_dpd_ready", dpd_ready);
	qc_add_str(res, "wake_pin", "D0 (P0.02 LOW)");

	if (!dcdc_reg1) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: REG1 DC-DC converter is not enabled");
	} else if (!vbat_adc_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: VBAT SAADC (P0.14/P0.31) measurement failed");
	} else if (!ichg_toggle_ok || !dpd_ready) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Charge-current switch or QSPI DPD check failed");
	} else if (vbat_mv >= 100 && (vbat_mv < 2500 || vbat_mv > 4500)) {
		qc_status_escalate(&res->status, QC_WARN);
		qc_set_summary(res, "WARN: VBAT reading outside typical LiPo range (2.5-4.5V)");
	} else {
		qc_set_summary(res, "DC-DC active, VBAT/BQ25101 OK & System OFF sleep ready");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
