/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_RF_BLE_H_
#define TEST_RF_BLE_H_

#include "qc_types.h"

/**
 * @brief Tier 7: BLE 5.x RF Capabilities & TX Power Sweep.
 *
 * Verifies LE 2M PHY, Coded PHY (125 kbps S=8), Extended Advertising with
 * DEVICEID manufacturer payload, and dynamic TX power sweep (0/+4/+8 dBm).
 */
void test_rf_ble_run(qc_context_t *ctx, qc_result_t *res);

/**
 * @brief Start/update BLE advertising at requested TX power (0, 4, or 8 dBm).
 *
 * @param ctx       QC context containing FICR DEVICEID.
 * @param tx_dbm    Target TX power level (0, 4, or 8).
 * @param coded_phy If true, use Extended Advertising on LE Coded PHY (S=8).
 * @return 0 on success, negative errno on failure.
 */
int test_rf_ble_set_tx_adv(const qc_context_t *ctx, int8_t tx_dbm,
			   bool coded_phy, int8_t *actual_dbm_out);

/**
 * @brief Stop active QC BLE advertising set.
 */
void test_rf_ble_stop_adv(void);

#endif /* TEST_RF_BLE_H_ */
