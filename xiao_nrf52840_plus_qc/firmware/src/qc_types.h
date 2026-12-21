/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef QC_TYPES_H_
#define QC_TYPES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <zephyr/sys/util.h>

#define QC_SUITE_VERSION      "1.0.0"
#define QC_BOARD_NAME         "xiao_ble/nrf52840"
#define QC_SKU_STRING         "102010672"
#define QC_MAX_METRICS        28U
#define QC_KEY_MAX_LEN        32U
#define QC_STR_MAX_LEN        48U
#define QC_SUMMARY_MAX_LEN    96U
#define QC_DEVICE_ID_HEX_LEN  17U
#define QC_TOTAL_TIERS        8U

#define QC_JSON_FRAME_START   "<<<QC_JSON_START>>>"
#define QC_JSON_FRAME_END     "<<<QC_JSON_END>>>"

typedef enum {
	QC_PASS = 0,
	QC_FAIL = 1,
	QC_WARN = 2,
	QC_SKIP = 3,
} qc_status_t;

typedef enum {
	QC_TIER_1_SILICON   = 1,
	QC_TIER_2_CLOCKS    = 2,
	QC_TIER_3_COMPUTE   = 3,
	QC_TIER_4_SECURITY  = 4,
	QC_TIER_5_QSPI      = 5,
	QC_TIER_6_IO_MATRIX = 6,
	QC_TIER_7_RF_BLE    = 7,
	QC_TIER_8_POWER     = 8,
} qc_tier_id_t;

typedef enum {
	QC_VAL_I64 = 0,
	QC_VAL_U64,
	QC_VAL_F64,
	QC_VAL_BOOL,
	QC_VAL_STR,
	QC_VAL_HEX32,
	QC_VAL_HEX64,
} qc_val_type_t;

typedef struct {
	char key[QC_KEY_MAX_LEN];
	qc_val_type_t type;
	uint8_t precision;
	union {
		int64_t i64;
		uint64_t u64;
		double f64;
		bool b;
		char str[QC_STR_MAX_LEN];
		uint32_t hex32;
		uint64_t hex64;
	} val;
} qc_metric_t;

typedef struct {
	qc_tier_id_t tier_id;
	const char *tier_name;
	qc_status_t status;
	uint32_t duration_ms;
	char summary[QC_SUMMARY_MAX_LEN];
	size_t metric_count;
	qc_metric_t metrics[QC_MAX_METRICS];
} qc_result_t;

typedef struct {
	bool jig_mode;
	char device_id_hex[QC_DEVICE_ID_HEX_LEN];
	uint32_t device_id_lo;
	uint32_t device_id_hi;
	bool hfxo_was_running_at_boot;
	bool lfxo_was_running_at_boot;
	uint32_t boot_hfxo_start_us;
	uint32_t boot_lfxo_start_ms;
} qc_context_t;

static inline const char *qc_status_str(qc_status_t status)
{
	switch (status) {
	case QC_PASS:
		return "PASS";
	case QC_FAIL:
		return "FAIL";
	case QC_WARN:
		return "WARN";
	case QC_SKIP:
		return "SKIP";
	default:
		return "FAIL";
	}
}

static inline void qc_status_escalate(qc_status_t *cur, qc_status_t next)
{
	if (next == QC_FAIL) {
		*cur = QC_FAIL;
	} else if (next == QC_WARN && *cur != QC_FAIL) {
		*cur = QC_WARN;
	}
}

static inline void qc_result_init(qc_result_t *res, qc_tier_id_t tier_id,
				  const char *tier_name)
{
	memset(res, 0, sizeof(*res));
	res->tier_id = tier_id;
	res->tier_name = tier_name;
	res->status = QC_PASS;
}

static inline void qc_set_summary(qc_result_t *res, const char *text)
{
	if (text == NULL) {
		res->summary[0] = '\0';
		return;
	}
	(void)snprintf(res->summary, sizeof(res->summary), "%s", text);
}

static inline qc_metric_t *qc_metric_alloc_slot(qc_result_t *res,
						const char *key,
						qc_val_type_t type)
{
	if (res->metric_count >= QC_MAX_METRICS) {
		return NULL;
	}
	qc_metric_t *m = &res->metrics[res->metric_count++];

	(void)snprintf(m->key, sizeof(m->key), "%s", key);
	m->type = type;
	m->precision = 2U;
	return m;
}

static inline void qc_add_i64(qc_result_t *res, const char *key, int64_t v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_I64);

	if (m != NULL) {
		m->val.i64 = v;
	}
}

static inline void qc_add_u64(qc_result_t *res, const char *key, uint64_t v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_U64);

	if (m != NULL) {
		m->val.u64 = v;
	}
}

static inline void qc_add_f64(qc_result_t *res, const char *key, double v,
			      uint8_t precision)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_F64);

	if (m != NULL) {
		m->val.f64 = v;
		m->precision = (precision > 6U) ? 6U : precision;
	}
}

static inline void qc_add_bool(qc_result_t *res, const char *key, bool v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_BOOL);

	if (m != NULL) {
		m->val.b = v;
	}
}

static inline void qc_add_str(qc_result_t *res, const char *key, const char *v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_STR);

	if (m != NULL) {
		(void)snprintf(m->val.str, sizeof(m->val.str), "%s",
			       (v != NULL) ? v : "");
	}
}

static inline void qc_add_hex32(qc_result_t *res, const char *key, uint32_t v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_HEX32);

	if (m != NULL) {
		m->val.hex32 = v;
	}
}

static inline void qc_add_hex64(qc_result_t *res, const char *key, uint64_t v)
{
	qc_metric_t *m = qc_metric_alloc_slot(res, key, QC_VAL_HEX64);

	if (m != NULL) {
		m->val.hex64 = v;
	}
}

/* Zero-heap JSON helper: append formatted text into fixed buffer */
static inline int qc_buf_append(char *buf, size_t cap, size_t *pos,
				const char *text)
{
	size_t len = strlen(text);

	if (*pos + len >= cap) {
		return -1;
	}
	memcpy(&buf[*pos], text, len);
	*pos += len;
	buf[*pos] = '\0';
	return 0;
}

/* Zero-heap JSON string escaper */
static inline int qc_buf_append_json_str(char *buf, size_t cap, size_t *pos,
					 const char *src)
{
	if (qc_buf_append(buf, cap, pos, "\"") != 0) {
		return -1;
	}
	for (const char *p = src; (p != NULL) && (*p != '\0'); ++p) {
		char esc[3] = { '\\', *p, '\0' };

		if (*p == '"' || *p == '\\') {
			if (qc_buf_append(buf, cap, pos, esc) != 0) {
				return -1;
			}
		} else if (*p == '\n') {
			if (qc_buf_append(buf, cap, pos, "\\n") != 0) {
				return -1;
			}
		} else if (*p == '\r') {
			if (qc_buf_append(buf, cap, pos, "\\r") != 0) {
				return -1;
			}
		} else if (*p == '\t') {
			if (qc_buf_append(buf, cap, pos, "\\t") != 0) {
				return -1;
			}
		} else if ((uint8_t)*p >= 0x20U) {
			if (*pos + 1U >= cap) {
				return -1;
			}
			buf[(*pos)++] = *p;
			buf[*pos] = '\0';
		}
	}
	return qc_buf_append(buf, cap, pos, "\"");
}

/* Fixed-point float formatting using integer math (no libc float printf dependency) */
static inline int qc_format_f64(char *out, size_t out_cap, double value,
				uint8_t precision)
{
	if (isnan(value) || isinf(value)) {
		return snprintf(out, out_cap, "null");
	}
	uint8_t prec = (precision > 6U) ? 6U : precision;
	uint32_t scale = 1U;

	for (uint8_t i = 0U; i < prec; ++i) {
		scale *= 10U;
	}
	bool neg = (value < 0.0);
	double abs_v = neg ? -value : value;
	uint64_t scaled = (uint64_t)(abs_v * (double)scale + 0.5);
	uint64_t int_part = scaled / scale;
	uint32_t frac_part = (uint32_t)(scaled % scale);

	if (prec == 0U) {
		return snprintf(out, out_cap, "%s%llu", neg ? "-" : "",
				(unsigned long long)int_part);
	}
	return snprintf(out, out_cap, "%s%llu.%0*u", neg ? "-" : "",
			(unsigned long long)int_part, (int)prec,
			(unsigned int)frac_part);
}

static inline int qc_result_to_json(const qc_result_t *res, char *buf,
				    size_t cap, size_t *pos)
{
	char tmp[80];
	int n;

	if (qc_buf_append(buf, cap, pos, "{\"tier\":") != 0) {
		return -1;
	}
	n = snprintf(tmp, sizeof(tmp), "%d,\"name\":", (int)res->tier_id);
	if (n < 0 || qc_buf_append(buf, cap, pos, tmp) != 0) {
		return -1;
	}
	if (qc_buf_append_json_str(buf, cap, pos,
				   res->tier_name ? res->tier_name : "") != 0) {
		return -1;
	}
	if (qc_buf_append(buf, cap, pos, ",\"status\":") != 0) {
		return -1;
	}
	if (qc_buf_append_json_str(buf, cap, pos,
				   qc_status_str(res->status)) != 0) {
		return -1;
	}
	n = snprintf(tmp, sizeof(tmp), ",\"duration_ms\":%u,\"summary\":",
		     (unsigned int)res->duration_ms);
	if (n < 0 || qc_buf_append(buf, cap, pos, tmp) != 0) {
		return -1;
	}
	if (qc_buf_append_json_str(buf, cap, pos, res->summary) != 0) {
		return -1;
	}
	if (qc_buf_append(buf, cap, pos, ",\"metrics\":{") != 0) {
		return -1;
	}

	for (size_t i = 0U; i < res->metric_count; ++i) {
		const qc_metric_t *m = &res->metrics[i];

		if (i > 0U && qc_buf_append(buf, cap, pos, ",") != 0) {
			return -1;
		}
		if (qc_buf_append_json_str(buf, cap, pos, m->key) != 0) {
			return -1;
		}
		if (qc_buf_append(buf, cap, pos, ":") != 0) {
			return -1;
		}

		switch (m->type) {
		case QC_VAL_I64:
			(void)snprintf(tmp, sizeof(tmp), "%lld",
				       (long long)m->val.i64);
			if (qc_buf_append(buf, cap, pos, tmp) != 0) {
				return -1;
			}
			break;
		case QC_VAL_U64:
			(void)snprintf(tmp, sizeof(tmp), "%llu",
				       (unsigned long long)m->val.u64);
			if (qc_buf_append(buf, cap, pos, tmp) != 0) {
				return -1;
			}
			break;
		case QC_VAL_F64:
			(void)qc_format_f64(tmp, sizeof(tmp), m->val.f64,
					    m->precision);
			if (qc_buf_append(buf, cap, pos, tmp) != 0) {
				return -1;
			}
			break;
		case QC_VAL_BOOL:
			if (qc_buf_append(buf, cap, pos,
					  m->val.b ? "true" : "false") != 0) {
				return -1;
			}
			break;
		case QC_VAL_STR:
			if (qc_buf_append_json_str(buf, cap, pos,
						   m->val.str) != 0) {
				return -1;
			}
			break;
		case QC_VAL_HEX32:
			(void)snprintf(tmp, sizeof(tmp), "\"0x%08X\"",
				       (unsigned int)m->val.hex32);
			if (qc_buf_append(buf, cap, pos, tmp) != 0) {
				return -1;
			}
			break;
		case QC_VAL_HEX64:
			(void)snprintf(tmp, sizeof(tmp), "\"0x%016llX\"",
				       (unsigned long long)m->val.hex64);
			if (qc_buf_append(buf, cap, pos, tmp) != 0) {
				return -1;
			}
			break;
		default:
			if (qc_buf_append(buf, cap, pos, "null") != 0) {
				return -1;
			}
			break;
		}
	}

	return qc_buf_append(buf, cap, pos, "}}");
}

#endif /* QC_TYPES_H_ */
