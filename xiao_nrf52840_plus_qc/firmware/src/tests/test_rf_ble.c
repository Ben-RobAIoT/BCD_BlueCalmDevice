/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_rf_ble.h"

#include <zephyr/kernel.h>
#include <zephyr/version.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/hci_vs.h>
#include <soc.h>
#include <string.h>

static bool s_bt_ready;
static struct bt_le_ext_adv *s_ext_adv;
static bool s_adv_active;
static char s_adv_name[32];
static uint8_t s_mfg_data[15]; /* 0xFFFF + "XQC" + 8B DEVICEID + tx_dbm + phy */

static int ensure_bt_enabled(void)
{
	if (s_bt_ready) {
		return 0;
	}
	int rc = bt_enable(NULL);

	if (rc == 0) {
		s_bt_ready = true;
	}
	return rc;
}

static int query_le_local_features(bool *has_2m, bool *has_coded,
				   bool *has_ext_adv)
{
	struct net_buf *rsp = NULL;
	int rc = bt_hci_cmd_send_sync(BT_HCI_OP_LE_READ_LOCAL_FEATURES, NULL, &rsp);

	if (rc != 0 || rsp == NULL) {
		*has_2m = false;
		*has_coded = false;
		*has_ext_adv = false;
		return rc ? rc : -EIO;
	}

	const struct bt_hci_rp_le_read_local_features *rp =
		(const struct bt_hci_rp_le_read_local_features *)rsp->data;

	*has_2m = BT_LE_FEAT_TEST(rp->features, BT_LE_FEAT_BIT_PHY_2M);
	*has_coded = BT_LE_FEAT_TEST(rp->features, BT_LE_FEAT_BIT_PHY_CODED);
	*has_ext_adv = BT_LE_FEAT_TEST(rp->features, BT_LE_FEAT_BIT_EXT_ADV);

	net_buf_unref(rsp);
	return 0;
}

static int hci_set_adv_tx_power(uint8_t adv_index, int8_t req_dbm,
				int8_t *actual_dbm_out)
{
	struct net_buf *buf = NULL;
	struct net_buf *rsp = NULL;
	struct bt_hci_cp_vs_write_tx_power_level *cp;
	struct bt_hci_rp_vs_write_tx_power_level *rp;

/* Zephyr v4.1+ / NCS v3.x replaced bt_hci_cmd_create() with bt_hci_cmd_alloc() */
#if defined(KERNEL_VERSION_NUMBER) && (KERNEL_VERSION_NUMBER >= ZEPHYR_VERSION(4, 1, 0))
	buf = bt_hci_cmd_alloc(K_FOREVER);
#else
	buf = bt_hci_cmd_create(BT_HCI_OP_VS_WRITE_TX_POWER_LEVEL, sizeof(*cp));
#endif
	if (buf == NULL) {
		return -ENOBUFS;
	}
	cp = net_buf_add(buf, sizeof(*cp));
	cp->handle_type = BT_HCI_VS_LL_HANDLE_TYPE_ADV;
	cp->handle = sys_cpu_to_le16(adv_index);
	cp->tx_power_level = req_dbm;

	int rc = bt_hci_cmd_send_sync(BT_HCI_OP_VS_WRITE_TX_POWER_LEVEL,
				      buf, &rsp);
	if (rc != 0 || rsp == NULL) {
		return rc ? rc : -EIO;
	}
	rp = (struct bt_hci_rp_vs_write_tx_power_level *)rsp->data;
	*actual_dbm_out = rp->selected_tx_power;
	net_buf_unref(rsp);
	return 0;
}

static void build_adv_payload(const qc_context_t *ctx, int8_t tx_dbm,
			      bool coded_phy)
{
	const char *last4 = (strlen(ctx->device_id_hex) >= 16U) ?
			    &ctx->device_id_hex[12] : "0000";

	(void)snprintf(s_adv_name, sizeof(s_adv_name), "XIAO_QC_%s", last4);
	(void)bt_set_name(s_adv_name);

	/* Company ID 0xFFFF (test/custom) + "XQC" + 8B DEVICEID + tx_dbm + phy */
	s_mfg_data[0] = 0xFFU;
	s_mfg_data[1] = 0xFFU;
	s_mfg_data[2] = (uint8_t)'X';
	s_mfg_data[3] = (uint8_t)'Q';
	s_mfg_data[4] = (uint8_t)'C';
	sys_put_be32(ctx->device_id_hi, &s_mfg_data[5]);
	sys_put_be32(ctx->device_id_lo, &s_mfg_data[9]);
	s_mfg_data[13] = (uint8_t)tx_dbm;
	s_mfg_data[14] = coded_phy ? 0x08U : 0x01U; /* 0x08=Coded S8, 0x01=1M */
}

void test_rf_ble_stop_adv(void)
{
	if (s_ext_adv != NULL) {
		if (s_adv_active) {
			(void)bt_le_ext_adv_stop(s_ext_adv);
			s_adv_active = false;
		}
		(void)bt_le_ext_adv_delete(s_ext_adv);
		s_ext_adv = NULL;
	}
}

int test_rf_ble_set_tx_adv(const qc_context_t *ctx, int8_t tx_dbm,
			   bool coded_phy, int8_t *actual_dbm_out)
{
	int rc = ensure_bt_enabled();

	if (rc != 0) {
		return rc;
	}

	test_rf_ble_stop_adv();
	build_adv_payload(ctx, tx_dbm, coded_phy);

	uint32_t opts = coded_phy ?
		(BT_LE_ADV_OPT_EXT_ADV | BT_LE_ADV_OPT_CODED |
		 BT_LE_ADV_OPT_REQUIRE_S8_CODING) :
		BT_LE_ADV_OPT_SCANNABLE;

	struct bt_le_adv_param param = BT_LE_ADV_PARAM_INIT(
		opts,
		BT_GAP_MS_TO_ADV_INTERVAL(40),
		BT_GAP_MS_TO_ADV_INTERVAL(60),
		NULL);

	rc = bt_le_ext_adv_create(&param, NULL, &s_ext_adv);
	if (rc != 0) {
		return rc;
	}

	uint8_t adv_idx = (uint8_t)bt_le_ext_adv_get_index(s_ext_adv);
	int8_t actual_dbm = tx_dbm;

	if (hci_set_adv_tx_power(adv_idx, tx_dbm, &actual_dbm) != 0) {
		actual_dbm = -127;
	}
	if (actual_dbm_out != NULL) {
		*actual_dbm_out = actual_dbm;
	}

	if (coded_phy) {
		const struct bt_data ad_ext[] = {
			BT_DATA_BYTES(BT_DATA_FLAGS,
				      (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
			BT_DATA(BT_DATA_NAME_COMPLETE, s_adv_name, strlen(s_adv_name)),
			BT_DATA(BT_DATA_MANUFACTURER_DATA, s_mfg_data, sizeof(s_mfg_data)),
		};

		rc = bt_le_ext_adv_set_data(s_ext_adv, ad_ext, ARRAY_SIZE(ad_ext), NULL, 0);
	} else {
		/* Legacy scannable adv: Flags + Mfg Data (20B <= 31B) and Name in scan rsp */
		const struct bt_data ad_legacy[] = {
			BT_DATA_BYTES(BT_DATA_FLAGS,
				      (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
			BT_DATA(BT_DATA_MANUFACTURER_DATA, s_mfg_data, sizeof(s_mfg_data)),
		};
		const struct bt_data sd_legacy[] = {
			BT_DATA(BT_DATA_NAME_COMPLETE, s_adv_name, strlen(s_adv_name)),
		};

		rc = bt_le_ext_adv_set_data(s_ext_adv, ad_legacy, ARRAY_SIZE(ad_legacy),
					    sd_legacy, ARRAY_SIZE(sd_legacy));
	}
	if (rc != 0) {
		test_rf_ble_stop_adv();
		return rc;
	}

	rc = bt_le_ext_adv_start(s_ext_adv, BT_LE_EXT_ADV_START_DEFAULT);
	if (rc != 0) {
		test_rf_ble_stop_adv();
		return rc;
	}
	s_adv_active = true;
	return 0;
}

void test_rf_ble_run(qc_context_t *ctx, qc_result_t *res)
{
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_7_RF_BLE, "BLE 5.x RF & TX Power Sweep");

	int bt_rc = ensure_bt_enabled();

	if (bt_rc != 0) {
		qc_add_bool(res, "bt_enable_ok", false);
		qc_add_i64(res, "bt_err", bt_rc);
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: bt_enable() failed");
		res->duration_ms = (uint32_t)(k_uptime_get() - t0);
		return;
	}

	bool has_2m = false;
	bool has_coded = false;
	bool has_ext_adv = false;

	(void)query_le_local_features(&has_2m, &has_coded, &has_ext_adv);

	/* Coded PHY (125 kbps S=8) Extended Advertising sanity check */
	int8_t coded_actual_dbm = -127;
	int coded_rc = test_rf_ble_set_tx_adv(ctx, 4, true, &coded_actual_dbm);

	if (coded_rc == 0) {
		k_sleep(K_MSEC(150));
		test_rf_ble_stop_adv();
	}

	/* TX Power Sweep: 0 dBm, +4 dBm, +8 dBm */
	int8_t actual_0 = -127;
	int8_t actual_4 = -127;
	int8_t actual_8 = -127;

	int rc0 = test_rf_ble_set_tx_adv(ctx, 0, false, &actual_0);

	if (rc0 == 0) {
		k_sleep(K_MSEC(CONFIG_QC_BLE_SWEEP_DWELL_MS));
	}
	int rc4 = test_rf_ble_set_tx_adv(ctx, 4, false, &actual_4);

	if (rc4 == 0) {
		k_sleep(K_MSEC(CONFIG_QC_BLE_SWEEP_DWELL_MS));
	}
	int rc8 = test_rf_ble_set_tx_adv(ctx, 8, false, &actual_8);

	if (rc8 == 0) {
		k_sleep(K_MSEC(CONFIG_QC_BLE_SWEEP_DWELL_MS));
	}
	test_rf_ble_stop_adv();

	bool sweep_ok = (rc0 == 0) && (rc4 == 0) && (rc8 == 0) &&
			(actual_0 == 0) && (actual_4 == 4) && (actual_8 == 8);

	qc_add_bool(res, "bt_enable_ok", true);
	qc_add_str(res, "adv_name", s_adv_name);
	qc_add_bool(res, "phy_2m_supported", has_2m);
	qc_add_bool(res, "phy_coded_supported", has_coded);
	qc_add_bool(res, "ext_adv_supported", has_ext_adv);
	qc_add_bool(res, "coded_adv_ok", coded_rc == 0);
	qc_add_bool(res, "tx_sweep_ok", sweep_ok);
	qc_add_i64(res, "tx_pwr_0_actual_dbm", actual_0);
	qc_add_i64(res, "tx_pwr_4_actual_dbm", actual_4);
	qc_add_i64(res, "tx_pwr_8_actual_dbm", actual_8);

	if (!has_2m || !has_coded || !has_ext_adv) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: BLE 5.x features missing (2M/Coded/ExtAdv)");
	} else if (coded_rc != 0) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Coded PHY (125kbps S=8) Extended Adv failed");
	} else if (!sweep_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: TX power sweep (0/+4/+8 dBm) mismatch");
	} else {
		qc_set_summary(res, "BLE 2M/Coded/ExtAdv & 0/+4/+8 dBm sweep OK");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
