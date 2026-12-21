/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_POWER_H_
#define TEST_POWER_H_

#include "qc_types.h"

/**
 * @brief Tier 8: DC-DC Regulators, VBAT ADC, BQ25101 Charger & Sleep Prep.
 *
 * Verifies NRF_POWER->DCDCEN/DCDCEN0, measures VBAT via P0.14 (active-low)
 * + P0.31 (AIN7) with the XIAO 1M/510k divider, reads BQ25101 CHG status on
 * P0.17, tests P0.13 charge current toggle (100mA/50mA), and confirms QSPI
 * Deep Power-Down readiness for <= 5 uA System OFF sleep.
 */
void test_power_run(qc_context_t *ctx, qc_result_t *res);

/**
 * @brief Enter nRF52840 System OFF deep sleep (wake via D0 / P0.02 LOW).
 */
void test_power_enter_system_off(void);

#endif /* TEST_POWER_H_ */
