/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_security.h"

#include <zephyr/kernel.h>
#include <psa/crypto.h>
#include <cmsis_core.h>
#include <math.h>
#include <string.h>

#define TRNG_SAMPLE_BYTES       1024U
#define SHA_BENCH_BYTES         4096U
#define CCM_BENCH_BYTES         1024U
#define TRNG_MIN_ENTROPY        7.50
#define TRNG_MIN_MONOBIT_P      0.001

/* Static buffers — zero dynamic heap usage */
static uint8_t s_trng_buf[TRNG_SAMPLE_BYTES];
static uint8_t s_sha_bench_buf[SHA_BENCH_BYTES];
static uint8_t s_ccm_plain[CCM_BENCH_BYTES];
static uint8_t s_ccm_cipher[CCM_BENCH_BYTES + 16U];
static uint8_t s_ccm_decr[CCM_BENCH_BYTES];
static uint8_t s_kat_out[64];
static uint8_t s_kat_decr[32];
static uint32_t s_byte_hist[256];
static bool s_psa_initialized;

/* RFC 3610 Section 8 Packet Vector #1 (AES-128-CCM, 8-byte MIC tag) */
static const uint8_t s_rfc3610_key[16] = {
	0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7,
	0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF
};
static const uint8_t s_rfc3610_nonce[13] = {
	0x00, 0x00, 0x00, 0x03, 0x02, 0x01, 0x00, 0xA0,
	0xA1, 0xA2, 0xA3, 0xA4, 0xA5
};
static const uint8_t s_rfc3610_aad[8] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07
};
static const uint8_t s_rfc3610_pt[23] = {
	0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
	0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
	0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E
};
static const uint8_t s_rfc3610_ct_tag[31] = {
	0x58, 0x8C, 0x97, 0x9A, 0x61, 0xC6, 0x63, 0xD2,
	0xF0, 0x66, 0xD0, 0xC2, 0xC0, 0xF9, 0x89, 0x80,
	0x6D, 0x5F, 0x6B, 0x61, 0xDA, 0xC3, 0x84,
	0x17, 0xE8, 0xD1, 0x2C, 0xFD, 0xF9, 0x26, 0xE0
};

/* FIPS 180-4 SHA-256 Known-Answer Test digests */
static const uint8_t s_sha256_empty[32] = {
	0xE3, 0xB0, 0xC4, 0x42, 0x98, 0xFC, 0x1C, 0x14,
	0x9A, 0xFB, 0xF4, 0xC8, 0x99, 0x6F, 0xB9, 0x24,
	0x27, 0xAE, 0x41, 0xE4, 0x64, 0x9B, 0x93, 0x4C,
	0xA4, 0x95, 0x99, 0x1B, 0x78, 0x52, 0xB8, 0x55
};
static const uint8_t s_sha256_abc[32] = {
	0xBA, 0x78, 0x16, 0xBF, 0x8F, 0x01, 0xCF, 0xEA,
	0x41, 0x41, 0x40, 0xDE, 0x5D, 0xAE, 0x22, 0x23,
	0xB0, 0x03, 0x61, 0xA3, 0x96, 0x17, 0x7A, 0x9C,
	0xB4, 0x10, 0xFF, 0x61, 0xF2, 0x00, 0x15, 0xAD
};
static const uint8_t s_sha256_448bit[32] = {
	0x24, 0x8D, 0x6A, 0x61, 0xD2, 0x06, 0x38, 0xB8,
	0xE5, 0xC0, 0x26, 0x93, 0x0C, 0x3E, 0x60, 0x39,
	0xA3, 0x3C, 0xE4, 0x59, 0x64, 0xFF, 0x21, 0x67,
	0xF6, 0xEC, 0xED, 0xD4, 0x19, 0xDB, 0x06, 0xC1
};

static bool run_aes_ccm_kat_and_bench(uint32_t *bench_1kb_us)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_key_id_t key_id = 0;
	psa_algorithm_t alg_kat = PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM, 8);
	size_t out_len = 0U;

	psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
	psa_set_key_lifetime(&attr, PSA_KEY_LIFETIME_VOLATILE);
	psa_set_key_algorithm(&attr, alg_kat);
	psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
	psa_set_key_bits(&attr, 128);

	psa_status_t st = psa_import_key(&attr, s_rfc3610_key,
					 sizeof(s_rfc3610_key), &key_id);
	psa_reset_key_attributes(&attr);
	if (st != PSA_SUCCESS) {
		return false;
	}

	st = psa_aead_encrypt(key_id, alg_kat,
			      s_rfc3610_nonce, sizeof(s_rfc3610_nonce),
			      s_rfc3610_aad, sizeof(s_rfc3610_aad),
			      s_rfc3610_pt, sizeof(s_rfc3610_pt),
			      s_kat_out, sizeof(s_kat_out), &out_len);
	if (st != PSA_SUCCESS || out_len != sizeof(s_rfc3610_ct_tag) ||
	    memcmp(s_kat_out, s_rfc3610_ct_tag, sizeof(s_rfc3610_ct_tag)) != 0) {
		(void)psa_destroy_key(key_id);
		return false;
	}

	size_t dec_len = 0U;

	st = psa_aead_decrypt(key_id, alg_kat,
			      s_rfc3610_nonce, sizeof(s_rfc3610_nonce),
			      s_rfc3610_aad, sizeof(s_rfc3610_aad),
			      s_kat_out, out_len,
			      s_kat_decr, sizeof(s_kat_decr), &dec_len);
	(void)psa_destroy_key(key_id);
	if (st != PSA_SUCCESS || dec_len != sizeof(s_rfc3610_pt) ||
	    memcmp(s_kat_decr, s_rfc3610_pt, sizeof(s_rfc3610_pt)) != 0) {
		return false;
	}

	/* 1 KB AES-128-CCM (16-byte tag) timing benchmark */
	psa_key_attributes_t bench_attr = PSA_KEY_ATTRIBUTES_INIT;

	psa_set_key_usage_flags(&bench_attr, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
	psa_set_key_lifetime(&bench_attr, PSA_KEY_LIFETIME_VOLATILE);
	psa_set_key_algorithm(&bench_attr, PSA_ALG_CCM);
	psa_set_key_type(&bench_attr, PSA_KEY_TYPE_AES);
	psa_set_key_bits(&bench_attr, 128);
	st = psa_import_key(&bench_attr, s_rfc3610_key, sizeof(s_rfc3610_key), &key_id);
	psa_reset_key_attributes(&bench_attr);
	if (st != PSA_SUCCESS) {
		return false;
	}

	for (size_t i = 0U; i < CCM_BENCH_BYTES; ++i) {
		s_ccm_plain[i] = (uint8_t)(i ^ 0x5AU);
	}

	uint32_t c0 = DWT->CYCCNT;

	st = psa_aead_encrypt(key_id, PSA_ALG_CCM,
			      s_rfc3610_nonce, sizeof(s_rfc3610_nonce),
			      s_rfc3610_aad, sizeof(s_rfc3610_aad),
			      s_ccm_plain, sizeof(s_ccm_plain),
			      s_ccm_cipher, sizeof(s_ccm_cipher), &out_len);
	if (st == PSA_SUCCESS) {
		st = psa_aead_decrypt(key_id, PSA_ALG_CCM,
				      s_rfc3610_nonce, sizeof(s_rfc3610_nonce),
				      s_rfc3610_aad, sizeof(s_rfc3610_aad),
				      s_ccm_cipher, out_len,
				      s_ccm_decr, sizeof(s_ccm_decr), &dec_len);
	}
	uint32_t c1 = DWT->CYCCNT;

	(void)psa_destroy_key(key_id);
	*bench_1kb_us = (c1 - c0) / 64U;

	return (st == PSA_SUCCESS) && (dec_len == CCM_BENCH_BYTES) &&
	       (memcmp(s_ccm_decr, s_ccm_plain, CCM_BENCH_BYTES) == 0);
}

static bool run_sha256_kat_and_bench(uint32_t *bench_4kb_us, uint8_t *pass_cnt)
{
	const uint8_t *msgs[3] = {
		(const uint8_t *)"",
		(const uint8_t *)"abc",
		(const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"
	};
	const size_t lens[3] = { 0U, 3U, 56U };
	const uint8_t *exp[3] = {
		s_sha256_empty,
		s_sha256_abc,
		s_sha256_448bit
	};

	*pass_cnt = 0U;
	for (size_t i = 0U; i < 3U; ++i) {
		uint8_t digest[32];
		size_t dlen = 0U;
		psa_status_t st = psa_hash_compute(PSA_ALG_SHA_256,
						   msgs[i], lens[i],
						   digest, sizeof(digest), &dlen);

		if (st == PSA_SUCCESS && dlen == 32U &&
		    memcmp(digest, exp[i], 32U) == 0) {
			(*pass_cnt)++;
		}
	}

	for (size_t i = 0U; i < SHA_BENCH_BYTES; ++i) {
		s_sha_bench_buf[i] = (uint8_t)((i * 31U + 17U) & 0xFFU);
	}

	uint8_t digest[32];
	size_t dlen = 0U;
	uint32_t c0 = DWT->CYCCNT;
	psa_status_t st = psa_hash_compute(PSA_ALG_SHA_256,
					   s_sha_bench_buf, sizeof(s_sha_bench_buf),
					   digest, sizeof(digest), &dlen);
	uint32_t c1 = DWT->CYCCNT;

	*bench_4kb_us = (c1 - c0) / 64U;
	return (*pass_cnt == 3U) && (st == PSA_SUCCESS) && (dlen == 32U);
}

static bool run_trng_entropy_test(double *entropy_out, uint32_t *ones_out,
				  double *monobit_p_out, uint32_t *repeats_out)
{
	psa_status_t st = psa_generate_random(s_trng_buf, sizeof(s_trng_buf));

	if (st != PSA_SUCCESS) {
		*entropy_out = 0.0;
		*ones_out = 0U;
		*monobit_p_out = 0.0;
		*repeats_out = 999U;
		return false;
	}

	memset(s_byte_hist, 0, sizeof(s_byte_hist));
	uint32_t ones = 0U;

	for (size_t i = 0U; i < TRNG_SAMPLE_BYTES; ++i) {
		uint8_t b = s_trng_buf[i];

		s_byte_hist[b]++;
		ones += (uint32_t)__builtin_popcount(b);
	}

	/* Shannon entropy in bits/byte (ideal = 8.0) */
	double entropy = 0.0;

	for (size_t i = 0U; i < 256U; ++i) {
		if (s_byte_hist[i] > 0U) {
			double p = (double)s_byte_hist[i] / (double)TRNG_SAMPLE_BYTES;

			entropy -= p * log2(p);
		}
	}

	/* NIST SP 800-22 Frequency (Monobit) Test */
	double n_bits = (double)TRNG_SAMPLE_BYTES * 8.0;
	double s_n = (2.0 * (double)ones) - n_bits;
	double s_obs = ((s_n < 0.0) ? -s_n : s_n) / sqrt(n_bits);
	double p_val = erfc(s_obs / 1.4142135623730951);

	/* Detect stuck/repeating 8-byte blocks */
	uint32_t repeats = 0U;

	for (size_t i = 0U; i + 16U <= TRNG_SAMPLE_BYTES; i += 8U) {
		if (memcmp(&s_trng_buf[i], &s_trng_buf[i + 8U], 8U) == 0) {
			repeats++;
		}
	}

	*entropy_out = entropy;
	*ones_out = ones;
	*monobit_p_out = p_val;
	*repeats_out = repeats;

	return (entropy >= TRNG_MIN_ENTROPY) &&
	       (p_val >= TRNG_MIN_MONOBIT_P) &&
	       (repeats == 0U);
}

void test_security_run(qc_context_t *ctx, qc_result_t *res)
{
	ARG_UNUSED(ctx);
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_4_SECURITY, "CryptoCell-310 & HW TRNG");

	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

	const bool cc310_dt_ok = IS_ENABLED(CONFIG_HAS_HW_NRF_CC310);

	if (!s_psa_initialized) {
		psa_status_t st = psa_crypto_init();

		if (st != PSA_SUCCESS) {
			qc_add_bool(res, "psa_init_ok", false);
			qc_add_i64(res, "psa_init_status", (int64_t)st);
			qc_status_escalate(&res->status, QC_FAIL);
			qc_set_summary(res, "FAIL: psa_crypto_init() failed");
			res->duration_ms = (uint32_t)(k_uptime_get() - t0);
			return;
		}
		s_psa_initialized = true;
	}

	uint32_t aes_1kb_us = 0U;
	bool aes_ok = run_aes_ccm_kat_and_bench(&aes_1kb_us);

	uint32_t sha_4kb_us = 0U;
	uint8_t sha_pass_cnt = 0U;
	bool sha_ok = run_sha256_kat_and_bench(&sha_4kb_us, &sha_pass_cnt);

	double entropy = 0.0;
	uint32_t ones = 0U;
	double monobit_p = 0.0;
	uint32_t repeats = 0U;
	bool trng_ok = run_trng_entropy_test(&entropy, &ones, &monobit_p, &repeats);

	qc_add_bool(res, "cc310_dt_present", cc310_dt_ok);
	qc_add_bool(res, "psa_init_ok", true);
	qc_add_bool(res, "aes_ccm_kat_ok", aes_ok);
	qc_add_u64(res, "aes_ccm_1kb_us", aes_1kb_us);
	qc_add_bool(res, "sha256_kat_ok", sha_ok);
	qc_add_u64(res, "sha256_vectors_passed", sha_pass_cnt);
	qc_add_u64(res, "sha256_4kb_us", sha_4kb_us);
	qc_add_bool(res, "trng_ok", trng_ok);
	qc_add_f64(res, "trng_shannon_entropy", entropy, 4U);
	qc_add_u64(res, "trng_monobit_ones", ones);
	qc_add_f64(res, "trng_monobit_p_value", monobit_p, 6U);
	qc_add_u64(res, "trng_repeat_blocks", repeats);

	if (!aes_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: AES-128-CCM RFC 3610 KAT failed");
	} else if (!sha_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: SHA-256 FIPS 180-4 KAT failed");
	} else if (!trng_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: HW TRNG entropy/monobit statistical check failed");
	} else if (!cc310_dt_ok) {
		qc_status_escalate(&res->status, QC_WARN);
		qc_set_summary(res, "WARN: KAT & TRNG passed, CC310 DT node not flagged");
	} else {
		qc_set_summary(res, "CC310 AES-CCM, SHA-256 KAT & TRNG entropy PASSED");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
