/* Author: Beniot Phan (Phan Bao Tin) */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/shell/shell.h>
#include <zephyr/drivers/uart.h>
#include <stdlib.h>
#include <string.h>

#if defined(CONFIG_USB_DEVICE_STACK) && !defined(CONFIG_USB_DEVICE_STACK_NEXT)
#include <zephyr/usb/usb_device.h>
#endif

#include "qc_types.h"
#include "tests/test_silicon.h"
#include "tests/test_clocks.h"
#include "tests/test_compute.h"
#include "tests/test_security.h"
#include "tests/test_qspi.h"
#include "tests/test_io_matrix.h"
#include "tests/test_rf_ble.h"
#include "tests/test_power.h"

/* Statically allocated context, results, and JSON serialization buffer (ZERO heap) */
static qc_context_t s_ctx;
static qc_result_t s_results[QC_TOTAL_TIERS];
static char s_json_buf[8192];

static void emit_json_frame(const struct shell *sh, const char *json)
{
	shell_print(sh, "%s", QC_JSON_FRAME_START);
	/* Chunk output so shell print buffer never truncates long JSON reports */
	size_t total = strlen(json);
	size_t off = 0U;

	while (off < total) {
		char chunk[192];
		size_t n = MIN(total - off, sizeof(chunk) - 1U);

		memcpy(chunk, &json[off], n);
		chunk[n] = '\0';
		shell_fprintf(sh, SHELL_NORMAL, "%s", chunk);
		off += n;
	}
	shell_fprintf(sh, SHELL_NORMAL, "\n");
	shell_print(sh, "%s", QC_JSON_FRAME_END);
}

static bool parse_jig_override(size_t argc, char **argv, bool default_val)
{
	for (size_t i = 1U; i < argc; ++i) {
		if (strcmp(argv[i], "--jig") == 0) {
			return true;
		}
		if (strcmp(argv[i], "--nojig") == 0) {
			return false;
		}
	}
	return default_val;
}

static void run_single_tier(int tier_num, qc_result_t *res)
{
	switch (tier_num) {
	case QC_TIER_1_SILICON:
		test_silicon_run(&s_ctx, res);
		break;
	case QC_TIER_2_CLOCKS:
		test_clocks_run(&s_ctx, res);
		break;
	case QC_TIER_3_COMPUTE:
		test_compute_run(&s_ctx, res);
		break;
	case QC_TIER_4_SECURITY:
		test_security_run(&s_ctx, res);
		break;
	case QC_TIER_5_QSPI:
		test_qspi_run(&s_ctx, res);
		break;
	case QC_TIER_6_IO_MATRIX:
		test_io_matrix_run(&s_ctx, res);
		break;
	case QC_TIER_7_RF_BLE:
		test_rf_ble_run(&s_ctx, res);
		break;
	case QC_TIER_8_POWER:
		test_power_run(&s_ctx, res);
		break;
	default:
		qc_result_init(res, (qc_tier_id_t)tier_num, "Unknown");
		res->status = QC_FAIL;
		qc_set_summary(res, "FAIL: Invalid tier number (expected 1..8)");
		break;
	}
}

static int cmd_qc_info(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	test_silicon_read_device_id(&s_ctx);
	size_t pos = 0U;

	s_json_buf[0] = '\0';
	(void)snprintf(s_json_buf, sizeof(s_json_buf),
		       "{\"cmd\":\"info\",\"suite_version\":\"%s\","
		       "\"board\":\"%s\",\"sku\":\"%s\","
		       "\"device_id\":\"%s\",\"jig_default\":%s,"
		       "\"ram_test_kb\":%d}",
		       QC_SUITE_VERSION, QC_BOARD_NAME, QC_SKU_STRING,
		       s_ctx.device_id_hex,
		       IS_ENABLED(CONFIG_QC_JIG_LOOPBACK_MODE) ? "true" : "false",
		       CONFIG_QC_RAM_TEST_SIZE_KB);
	ARG_UNUSED(pos);
	emit_json_frame(sh, s_json_buf);
	return 0;
}

static int cmd_qc_run(const struct shell *sh, size_t argc, char **argv)
{
	s_ctx.jig_mode = parse_jig_override(
		argc, argv, IS_ENABLED(CONFIG_QC_JIG_LOOPBACK_MODE));

	test_silicon_read_device_id(&s_ctx);

	int64_t t_suite_start = k_uptime_get();
	qc_status_t overall = QC_PASS;

	for (int t = 1; t <= (int)QC_TOTAL_TIERS; ++t) {
		run_single_tier(t, &s_results[t - 1]);
		qc_status_escalate(&overall, s_results[t - 1].status);
	}

	uint32_t total_ms = (uint32_t)(k_uptime_get() - t_suite_start);
	size_t pos = 0U;
	char hdr[256];

	s_json_buf[0] = '\0';
	(void)snprintf(hdr, sizeof(hdr),
		       "{\"cmd\":\"run\",\"suite_version\":\"%s\","
		       "\"board\":\"%s\",\"sku\":\"%s\","
		       "\"device_id\":\"%s\",\"jig_mode\":%s,"
		       "\"overall_status\":\"%s\",\"total_duration_ms\":%u,"
		       "\"tiers\":[",
		       QC_SUITE_VERSION, QC_BOARD_NAME, QC_SKU_STRING,
		       s_ctx.device_id_hex,
		       s_ctx.jig_mode ? "true" : "false",
		       qc_status_str(overall),
		       (unsigned int)total_ms);

	if (qc_buf_append(s_json_buf, sizeof(s_json_buf), &pos, hdr) != 0) {
		shell_error(sh, "JSON buffer overflow (header)");
		return -ENOMEM;
	}

	for (size_t i = 0U; i < QC_TOTAL_TIERS; ++i) {
		if (i > 0U &&
		    qc_buf_append(s_json_buf, sizeof(s_json_buf), &pos, ",") != 0) {
			shell_error(sh, "JSON buffer overflow (separator)");
			return -ENOMEM;
		}
		if (qc_result_to_json(&s_results[i], s_json_buf,
				      sizeof(s_json_buf), &pos) != 0) {
			shell_error(sh, "JSON buffer overflow (tier %u)",
				    (unsigned int)(i + 1U));
			return -ENOMEM;
		}
	}

	if (qc_buf_append(s_json_buf, sizeof(s_json_buf), &pos, "]}") != 0) {
		shell_error(sh, "JSON buffer overflow (footer)");
		return -ENOMEM;
	}

	emit_json_frame(sh, s_json_buf);
	return (overall == QC_FAIL) ? -EIO : 0;
}

static int cmd_qc_tier(const struct shell *sh, size_t argc, char **argv)
{
	if (argc < 2U) {
		shell_error(sh, "Usage: qc tier <1..8> [--jig|--nojig]");
		return -EINVAL;
	}

	int tier_num = (int)strtol(argv[1], NULL, 10);

	if (tier_num < 1 || tier_num > (int)QC_TOTAL_TIERS) {
		shell_error(sh, "Invalid tier '%s' (must be 1..8)", argv[1]);
		return -EINVAL;
	}

	s_ctx.jig_mode = parse_jig_override(
		argc, argv, IS_ENABLED(CONFIG_QC_JIG_LOOPBACK_MODE));
	test_silicon_read_device_id(&s_ctx);

	qc_result_t *res = &s_results[tier_num - 1];

	run_single_tier(tier_num, res);

	size_t pos = 0U;

	s_json_buf[0] = '\0';
	if (qc_result_to_json(res, s_json_buf, sizeof(s_json_buf), &pos) != 0) {
		shell_error(sh, "JSON buffer overflow");
		return -ENOMEM;
	}
	emit_json_frame(sh, s_json_buf);
	return (res->status == QC_FAIL) ? -EIO : 0;
}

static int cmd_qc_ble_tx(const struct shell *sh, size_t argc, char **argv)
{
	if (argc < 2U) {
		shell_error(sh, "Usage: qc ble_tx <0|4|8|coded|off>");
		return -EINVAL;
	}

	test_silicon_read_device_id(&s_ctx);

	if (strcmp(argv[1], "off") == 0) {
		test_rf_ble_stop_adv();
		(void)snprintf(s_json_buf, sizeof(s_json_buf),
			       "{\"cmd\":\"ble_tx\",\"state\":\"OFF\","
			       "\"device_id\":\"%s\"}", s_ctx.device_id_hex);
		emit_json_frame(sh, s_json_buf);
		return 0;
	}

	bool coded = false;
	int8_t req_dbm = 0;

	if (strcmp(argv[1], "coded") == 0) {
		coded = true;
		req_dbm = 4;
	} else if (strcmp(argv[1], "0") == 0) {
		req_dbm = 0;
	} else if (strcmp(argv[1], "4") == 0) {
		req_dbm = 4;
	} else if (strcmp(argv[1], "8") == 0) {
		req_dbm = 8;
	} else {
		shell_error(sh, "Invalid power arg '%s' (expected 0|4|8|coded|off)",
			    argv[1]);
		return -EINVAL;
	}

	int8_t actual_dbm = -127;
	int rc = test_rf_ble_set_tx_adv(&s_ctx, req_dbm, coded, &actual_dbm);

	if (rc != 0) {
		(void)snprintf(s_json_buf, sizeof(s_json_buf),
			       "{\"cmd\":\"ble_tx\",\"state\":\"ERROR\","
			       "\"err\":%d}", rc);
		emit_json_frame(sh, s_json_buf);
		return rc;
	}

	(void)snprintf(s_json_buf, sizeof(s_json_buf),
		       "{\"cmd\":\"ble_tx\",\"state\":\"ON\","
		       "\"device_id\":\"%s\",\"req_dbm\":%d,"
		       "\"actual_dbm\":%d,\"coded_phy\":%s}",
		       s_ctx.device_id_hex, (int)req_dbm, (int)actual_dbm,
		       coded ? "true" : "false");
	emit_json_frame(sh, s_json_buf);
	return 0;
}

static int cmd_qc_sleep(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	test_silicon_read_device_id(&s_ctx);
	(void)snprintf(s_json_buf, sizeof(s_json_buf),
		       "{\"cmd\":\"sleep\",\"state\":\"ENTERING_SYSTEM_OFF\","
		       "\"wake\":\"D0 (P0.02 LOW)\",\"device_id\":\"%s\"}",
		       s_ctx.device_id_hex);
	emit_json_frame(sh, s_json_buf);

	test_power_enter_system_off();
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sub_qc,
	SHELL_CMD(info,   NULL, "Show DUT identity and QC suite metadata (JSON)", cmd_qc_info),
	SHELL_CMD(run,    NULL, "Run all 8 QC tiers [--jig|--nojig] (JSON)", cmd_qc_run),
	SHELL_CMD(tier,   NULL, "Run single tier <1..8> [--jig|--nojig] (JSON)", cmd_qc_tier),
	SHELL_CMD(ble_tx, NULL, "Control BLE adv TX power <0|4|8|coded|off>", cmd_qc_ble_tx),
	SHELL_CMD(sleep,  NULL, "Enter System OFF deep sleep (<=5uA, wake D0 LOW)", cmd_qc_sleep),
	SHELL_SUBCMD_SET_END
);

SHELL_CMD_REGISTER(qc, &sub_qc, "XIAO nRF52840 Plus Authenticity & QC Suite", NULL);

int main(void)
{
	memset(&s_ctx, 0, sizeof(s_ctx));
	s_ctx.jig_mode = IS_ENABLED(CONFIG_QC_JIG_LOOPBACK_MODE);

	/* Capture HFXO/LFXO cold-boot state and startup timings early */
	test_clocks_capture_boot(&s_ctx);
	test_silicon_read_device_id(&s_ctx);

#if defined(CONFIG_USB_DEVICE_STACK) && !defined(CONFIG_USB_DEVICE_STACK_NEXT)
	/* Legacy USB stack fallback for NCS v2.7.x */
	(void)usb_enable(NULL);
#endif

	/* Brief pause allows USB CDC-ACM host enumeration */
	k_sleep(K_MSEC(500));

	/* Idle heartbeat loop; all QC actions are driven via Zephyr Shell */
	while (1) {
		k_sleep(K_SECONDS(10));
	}
	return 0;
}
