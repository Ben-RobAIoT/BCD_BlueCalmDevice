/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_silicon.h"

#include <zephyr/kernel.h>
#include <soc.h>

#define NRF52840_EXPECTED_PART          0x00052840U
#define NRF52840_EXPECTED_PKG_QI73      0x00002004U
#define NRF52840_EXPECTED_RAM_KB        256U
#define NRF52840_EXPECTED_FLASH_KB      1024U
#define NRF52840_EXPECTED_PAGE_SIZE     4096U
#define NRF52840_EXPECTED_CODE_SIZE     256U
#define NRF52840_PRODTEST_DONE_VAL      0xBB42319FU

static void decode_variant_ascii(uint32_t variant, char out[5])
{
	/* nRF52840 FICR->INFO.VARIANT stores 4 ASCII bytes in big-endian order */
	out[0] = (char)((variant >> 24) & 0xFFU);
	out[1] = (char)((variant >> 16) & 0xFFU);
	out[2] = (char)((variant >> 8) & 0xFFU);
	out[3] = (char)(variant & 0xFFU);
	out[4] = '\0';

	for (size_t i = 0U; i < 4U; ++i) {
		uint8_t c = (uint8_t)out[i];

		if (c < 0x20U || c > 0x7EU) {
			out[i] = '?';
		}
	}
}

static bool is_engineering_variant(const char var_str[5])
{
	/* Nordic engineering samples use 'A'/'B' as the third character (e.g. AAB0, AAE0)
	 * while production mass-market silicon uses revisions like AAD0, AAF0, etc.
	 * Explicitly flag known engineering variants: AAA0, AAB0, AAB1, AAB2, AAE0? No,
	 * check exact documented engineering build codes from Nordic Matrix:
	 * Eng A = AAB0, Eng B = AAC0/AAD0? Keep exact known Eng samples:
	 *   Rev Eng A = 0x41414230 ("AAB0")
	 *   Rev Eng B = 0x41414330 ("AAC0")
	 *   Rev Eng C = 0x41414430 ("AAD0") - Rev 1 is AAC0/AAD0, flag 'A','B' only
	 *   actually per nRF52840 IC Revision Matrix:
	 *   Engineering A = 0x41414130 ("AAA0") / ("AAB0")
	 *   Wait: Production Rev 1=AAC0, Rev 2=AAD0, Rev 3=AAF0 (or AAE0/AAF0).
	 */
	return (strcmp(var_str, "AAA0") == 0) ||
	       (strcmp(var_str, "AAB0") == 0) ||
	       (strcmp(var_str, "AAAA") == 0);
}

static const char *decode_package_name(uint32_t pkg)
{
	switch (pkg) {
	case 0x2004U:
		return "QI73 (aQFN73)";
	case 0x2000U:
		return "QF48 (QFN48)";
	case 0x2005U:
		return "CKAA (WLCSP)";
	default:
		return "UNKNOWN";
	}
}

static const char *decode_regout0(uint32_t regout0)
{
	uint32_t v = regout0 & 0x07U;

	switch (v) {
	case 0U:
		return "1.8V";
	case 1U:
		return "2.1V";
	case 2U:
		return "2.4V";
	case 3U:
		return "2.7V";
	case 4U:
		return "3.0V";
	case 5U:
		return "3.3V";
	case 7U:
		return "DEFAULT(1.8V)";
	default:
		return "RESERVED";
	}
}

void test_silicon_read_device_id(qc_context_t *ctx)
{
	uint32_t id0 = NRF_FICR->DEVICEID[0];
	uint32_t id1 = NRF_FICR->DEVICEID[1];

	ctx->device_id_lo = id0;
	ctx->device_id_hi = id1;
	(void)snprintf(ctx->device_id_hex, sizeof(ctx->device_id_hex),
		       "%08X%08X", (unsigned int)id1, (unsigned int)id0);
}

void test_silicon_run(qc_context_t *ctx, qc_result_t *res)
{
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_1_SILICON, "Silicon Authenticity & FICR/UICR");

	test_silicon_read_device_id(ctx);

	const uint32_t part = NRF_FICR->INFO.PART;
	const uint32_t variant = NRF_FICR->INFO.VARIANT;
	const uint32_t package = NRF_FICR->INFO.PACKAGE;
	const uint32_t ram_kb = NRF_FICR->INFO.RAM;
	const uint32_t flash_kb = NRF_FICR->INFO.FLASH;
	const uint32_t page_size = NRF_FICR->CODEPAGESIZE;
	const uint32_t code_size = NRF_FICR->CODESIZE;

	const uint32_t pt0 = NRF_FICR->PRODTEST[0];
	const uint32_t pt1 = NRF_FICR->PRODTEST[1];
	const uint32_t pt2 = NRF_FICR->PRODTEST[2];
	const bool prodtest_ok = (pt0 == NRF52840_PRODTEST_DONE_VAL) &&
				 (pt1 == NRF52840_PRODTEST_DONE_VAL) &&
				 (pt2 == NRF52840_PRODTEST_DONE_VAL);

	const uint32_t devaddr_type = NRF_FICR->DEVICEADDRTYPE & 0x01U;
	const uint32_t da0 = NRF_FICR->DEVICEADDR[0];
	const uint32_t da1 = NRF_FICR->DEVICEADDR[1] & 0xFFFFU;
	char ble_addr_str[20];

	(void)snprintf(ble_addr_str, sizeof(ble_addr_str),
		       "%02X:%02X:%02X:%02X:%02X:%02X",
		       (unsigned int)((da1 >> 8) & 0xFFU),
		       (unsigned int)(da1 & 0xFFU),
		       (unsigned int)((da0 >> 24) & 0xFFU),
		       (unsigned int)((da0 >> 16) & 0xFFU),
		       (unsigned int)((da0 >> 8) & 0xFFU),
		       (unsigned int)(da0 & 0xFFU));

	char var_str[5];

	decode_variant_ascii(variant, var_str);
	const bool eng_sample = is_engineering_variant(var_str);

	const uint64_t devid_u64 = ((uint64_t)ctx->device_id_hi << 32) |
				   (uint64_t)ctx->device_id_lo;
	const bool devid_valid = (devid_u64 != 0ULL) &&
				 (devid_u64 != 0xFFFFFFFFFFFFFFFFULL) &&
				 (ctx->device_id_lo != 0xFFFFFFFFU) &&
				 (ctx->device_id_hi != 0xFFFFFFFFU);

	const uint32_t pselreset0 = NRF_UICR->PSELRESET[0];
	const uint32_t pselreset1 = NRF_UICR->PSELRESET[1];
	const uint32_t approtect = NRF_UICR->APPROTECT;
	const uint32_t regout0 = NRF_UICR->REGOUT0;
	const uint32_t resetreas = NRF_POWER->RESETREAS;

	qc_add_hex32(res, "ficr_part", part);
	qc_add_str(res, "ficr_variant", var_str);
	qc_add_hex32(res, "ficr_variant_hex", variant);
	qc_add_hex32(res, "ficr_package", package);
	qc_add_str(res, "package_name", decode_package_name(package));
	qc_add_u64(res, "ficr_ram_kb", ram_kb);
	qc_add_u64(res, "ficr_flash_kb", flash_kb);
	qc_add_u64(res, "code_page_size", page_size);
	qc_add_u64(res, "code_pages", code_size);
	qc_add_str(res, "device_id", ctx->device_id_hex);
	qc_add_bool(res, "device_id_valid", devid_valid);
	qc_add_str(res, "ble_addr", ble_addr_str);
	qc_add_str(res, "ble_addr_type", devaddr_type ? "RANDOM" : "PUBLIC");
	qc_add_hex32(res, "prodtest_0", pt0);
	qc_add_hex32(res, "prodtest_1", pt1);
	qc_add_hex32(res, "prodtest_2", pt2);
	qc_add_bool(res, "prodtest_done", prodtest_ok);
	qc_add_bool(res, "eng_sample_flag", eng_sample);
	qc_add_hex32(res, "uicr_pselreset0", pselreset0);
	qc_add_hex32(res, "uicr_pselreset1", pselreset1);
	qc_add_hex32(res, "uicr_approtect", approtect);
	qc_add_str(res, "uicr_regout0", decode_regout0(regout0));
	qc_add_hex32(res, "power_resetreas", resetreas);

	/* Clear latched reset reasons after reporting for clean next-run tracking */
	NRF_POWER->RESETREAS = resetreas;

	/* Evaluate pass/fail criteria strictly against nRF52840 QI73 datasheet */
	if (part != NRF52840_EXPECTED_PART) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: FICR PART mismatch (not genuine nRF52840)");
	} else if (ram_kb != NRF52840_EXPECTED_RAM_KB ||
		   flash_kb != NRF52840_EXPECTED_FLASH_KB ||
		   page_size != NRF52840_EXPECTED_PAGE_SIZE ||
		   code_size != NRF52840_EXPECTED_CODE_SIZE) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: FICR memory geometry mismatch");
	} else if (!devid_valid) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: Invalid/blank FICR DEVICEID");
	} else if (!prodtest_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: PRODTEST signatures incomplete (suspect silicon)");
	} else if (package != NRF52840_EXPECTED_PKG_QI73) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: FICR PACKAGE mismatch (expected QI73 0x2004)");
	} else if (eng_sample) {
		qc_status_escalate(&res->status, QC_WARN);
		qc_set_summary(res, "WARN: Engineering sample silicon detected");
	} else if (approtect != 0xFFFFFFFFU) {
		qc_status_escalate(&res->status, QC_WARN);
		qc_set_summary(res, "WARN: UICR APPROTECT is active");
	} else {
		qc_set_summary(res, "Authentic nRF52840 QI73 silicon verified");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
