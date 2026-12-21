/* Author: Beniot Phan (Phan Bao Tin) */
#ifndef TEST_IO_MATRIX_H_
#define TEST_IO_MATRIX_H_

#include "qc_types.h"

/**
 * @brief Tier 6: 20-GPIO Matrix, RGB LEDs, UART/SPI Loopback, I2S & 6-ch SAADC.
 *
 * Scans D0-D19 for stuck rails and pin-to-pin shorts (accounting for expected
 * loopback jumper pairs in jig mode), runs the active-low RGB LED sequence,
 * tests UART0 (D6->D7), UART1 (D15->D14), SPI0 (D10->D9),
 * SPI1 (D19->D18), I2S0 clock generation (D11/D12/D13), and 6-ch SAADC (D0-D5).
 */
void test_io_matrix_run(qc_context_t *ctx, qc_result_t *res);

/**
 * @brief Force RGB User LEDs off (used prior to System OFF deep sleep).
 */
void test_io_matrix_leds_off(void);

#endif /* TEST_IO_MATRIX_H_ */
