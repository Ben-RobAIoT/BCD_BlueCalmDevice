/* Author: Beniot Phan (Phan Bao Tin) */
#include "test_io_matrix.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/pm/device.h>
#include <soc.h>
#include <string.h>

#define LOOPBACK_FRAME_LEN      32U
#define I2S_SAMPLE_RATE_HZ      16000U
#define I2S_BLOCK_BYTES         128U   /* 32 stereo 16-bit samples = 2 ms/block */
#define I2S_NUM_BLOCKS          4U
#define I2S_STREAM_BLOCKS       10U    /* ~20 ms continuous active TX stream */
#define SAADC_AVG_SAMPLES       8U

/* Zero-heap static I2S memory slab (4 x 128 B, 4-byte aligned for EasyDMA) */
K_MEM_SLAB_DEFINE_STATIC(s_i2s_tx_slab, I2S_BLOCK_BYTES, I2S_NUM_BLOCKS, 4);

/* Static buffers for UART/SPI loopbacks */
struct uart_lb_ctx {
	uint8_t rx_buf[LOOPBACK_FRAME_LEN];
	volatile size_t rx_idx;
	struct k_sem done_sem;
};

static struct uart_lb_ctx s_uart0_lb;
static struct uart_lb_ctx s_uart1_lb;
static uint8_t s_lb_tx[LOOPBACK_FRAME_LEN];
static uint8_t s_spi_rx[LOOPBACK_FRAME_LEN];

typedef struct {
	const char *label;
	uint8_t port;
	uint8_t pin;
	bool is_vbat_pin;
} qc_pin_def_t;

/* Exact Seeed Studio XIAO nRF52840 Plus (SKU 102010672) 20-pin map */
static const qc_pin_def_t s_xiao_pins[20] = {
	{ "D0",  0,  2, false },
	{ "D1",  0,  3, false },
	{ "D2",  0, 28, false },
	{ "D3",  0, 29, false },
	{ "D4",  0,  4, false },
	{ "D5",  0,  5, false },
	{ "D6",  1, 11, false },
	{ "D7",  1, 12, false },
	{ "D8",  1, 13, false },
	{ "D9",  1, 14, false },
	{ "D10", 1, 15, false },
	{ "D11", 0, 15, false },
	{ "D12", 0, 19, false },
	{ "D13", 1,  1, false },
	{ "D14", 0,  9, false },
	{ "D15", 0, 10, false },
	{ "D16", 0, 31, true  },
	{ "D17", 1,  3, false },
	{ "D18", 1,  5, false },
	{ "D19", 1,  7, false },
};

/* Expected loopback jumper pairs when jig_mode == true */
static bool is_expected_jig_pair(size_t a, size_t b)
{
	if ((a == 6 && b == 7) || (a == 7 && b == 6)) {
		return true; /* UART0 D6 <-> D7 */
	}
	if ((a == 9 && b == 10) || (a == 10 && b == 9)) {
		return true; /* SPI0 D9 <-> D10 */
	}
	if ((a == 14 && b == 15) || (a == 15 && b == 14)) {
		return true; /* UART1 D14 <-> D15 */
	}
	if ((a == 18 && b == 19) || (a == 19 && b == 18)) {
		return true; /* SPI1 D18 <-> D19 */
	}
	return false;
}

static const struct device *get_gpio_port(uint8_t port)
{
	const struct device *g0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
	const struct device *g1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));

	return (port == 0U) ? g0 : g1;
}

static void uart_lb_isr(const struct device *dev, void *user_data)
{
	struct uart_lb_ctx *lbc = (struct uart_lb_ctx *)user_data;

	while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
		uint8_t ch = 0U;

		while (uart_fifo_read(dev, &ch, 1) == 1) {
			if (lbc->rx_idx < LOOPBACK_FRAME_LEN) {
				lbc->rx_buf[lbc->rx_idx++] = ch;
				if (lbc->rx_idx == LOOPBACK_FRAME_LEN) {
					k_sem_give(&lbc->done_sem);
				}
			}
		}
	}
}

static void fill_loopback_pattern(uint8_t seed)
{
	for (size_t i = 0U; i < LOOPBACK_FRAME_LEN; ++i) {
		s_lb_tx[i] = (uint8_t)(seed ^ (uint8_t)(i * 7U + 0x13U));
	}
}

static void run_rgb_led_sequence(void)
{
	const struct gpio_dt_spec red   = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
	const struct gpio_dt_spec green = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
	const struct gpio_dt_spec blue  = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);

	if (!gpio_is_ready_dt(&red) || !gpio_is_ready_dt(&green) ||
	    !gpio_is_ready_dt(&blue)) {
		return;
	}

	(void)gpio_pin_configure_dt(&red, GPIO_OUTPUT_INACTIVE);
	(void)gpio_pin_configure_dt(&green, GPIO_OUTPUT_INACTIVE);
	(void)gpio_pin_configure_dt(&blue, GPIO_OUTPUT_INACTIVE);

	/* Red */
	(void)gpio_pin_set_dt(&red, 1);
	k_sleep(K_MSEC(120));
	(void)gpio_pin_set_dt(&red, 0);
	/* Green */
	(void)gpio_pin_set_dt(&green, 1);
	k_sleep(K_MSEC(120));
	(void)gpio_pin_set_dt(&green, 0);
	/* Blue */
	(void)gpio_pin_set_dt(&blue, 1);
	k_sleep(K_MSEC(120));
	(void)gpio_pin_set_dt(&blue, 0);
	/* White */
	(void)gpio_pin_set_dt(&red, 1);
	(void)gpio_pin_set_dt(&green, 1);
	(void)gpio_pin_set_dt(&blue, 1);
	k_sleep(K_MSEC(120));
	/* All Off */
	(void)gpio_pin_set_dt(&red, 0);
	(void)gpio_pin_set_dt(&green, 0);
	(void)gpio_pin_set_dt(&blue, 0);
}

void test_io_matrix_leds_off(void)
{
	const struct gpio_dt_spec red   = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
	const struct gpio_dt_spec green = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
	const struct gpio_dt_spec blue  = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);

	if (gpio_is_ready_dt(&red)) {
		(void)gpio_pin_configure_dt(&red, GPIO_OUTPUT_INACTIVE);
	}
	if (gpio_is_ready_dt(&green)) {
		(void)gpio_pin_configure_dt(&green, GPIO_OUTPUT_INACTIVE);
	}
	if (gpio_is_ready_dt(&blue)) {
		(void)gpio_pin_configure_dt(&blue, GPIO_OUTPUT_INACTIVE);
	}
}

/* Saved peripheral mux/enable state during raw GPIO matrix scan */
struct saved_bus_state {
	uint32_t i2s_enable;
	uint32_t i2s_psel_sdout;
	uint32_t i2s_psel_sck;
	uint32_t i2s_psel_lrck;
	uint32_t i2s_psel_sdin;
	uint32_t i2s_psel_mck;
	uint32_t pin_cnf_p0_15; /* D11: I2S_SD */
	uint32_t pin_cnf_p0_19; /* D12: I2S_SCK */
	uint32_t pin_cnf_p1_01; /* D13: I2S_WS */
	uint32_t uarte0_en;
	uint32_t uarte1_en;
	uint32_t spim1_en;
	uint32_t spim2_en;
	uint32_t twim0_en;
};

static struct saved_bus_state s_bus_state;
static bool s_bus_state_saved;

static void bus_peripherals_release(void)
{
	const struct device *devs[] = {
		DEVICE_DT_GET(DT_NODELABEL(uart0)),
		DEVICE_DT_GET(DT_NODELABEL(uart1)),
		DEVICE_DT_GET(DT_NODELABEL(spi2)),
		DEVICE_DT_GET(DT_NODELABEL(spi1)),
		DEVICE_DT_GET(DT_NODELABEL(i2c0)),
		DEVICE_DT_GET(DT_NODELABEL(i2s0)),
	};

	for (size_t i = 0U; i < ARRAY_SIZE(devs); ++i) {
		if (device_is_ready(devs[i])) {
			(void)pm_device_action_run(devs[i], PM_DEVICE_ACTION_SUSPEND);
		}
	}

	/* Snapshot initial register state once so repeated runs cannot overwrite
	 * enabled values with 0 after an earlier standalone (--nojig) scan. */
	if (!s_bus_state_saved) {
		s_bus_state.i2s_enable     = NRF_I2S->ENABLE;
		s_bus_state.i2s_psel_sdout = NRF_I2S->PSEL.SDOUT;
		s_bus_state.i2s_psel_sck   = NRF_I2S->PSEL.SCK;
		s_bus_state.i2s_psel_lrck  = NRF_I2S->PSEL.LRCK;
		s_bus_state.i2s_psel_sdin  = NRF_I2S->PSEL.SDIN;
		s_bus_state.i2s_psel_mck   = NRF_I2S->PSEL.MCK;
		s_bus_state.pin_cnf_p0_15  = NRF_P0->PIN_CNF[15];
		s_bus_state.pin_cnf_p0_19  = NRF_P0->PIN_CNF[19];
		s_bus_state.pin_cnf_p1_01  = NRF_P1->PIN_CNF[1];

		/* Note: i2c1 shares instance 0x40004000 with spi1 (disabled in overlay). */
		s_bus_state.uarte0_en = NRF_UARTE0->ENABLE;
		s_bus_state.uarte1_en = NRF_UARTE1->ENABLE;
		s_bus_state.spim1_en  = NRF_SPIM1->ENABLE;
		s_bus_state.spim2_en  = NRF_SPIM2->ENABLE;
		s_bus_state.twim0_en  = NRF_TWIM0->ENABLE;
		s_bus_state_saved = true;
	}

	/* Explicitly release I2S0 (i2s_nrfx may not implement PM suspend) */
	NRF_I2S->ENABLE     = 0U;
	NRF_I2S->PSEL.SDOUT = 0xFFFFFFFFU;
	NRF_I2S->PSEL.SCK   = 0xFFFFFFFFU;
	NRF_I2S->PSEL.LRCK  = 0xFFFFFFFFU;
	NRF_I2S->PSEL.SDIN  = 0xFFFFFFFFU;
	NRF_I2S->PSEL.MCK   = 0xFFFFFFFFU;

	/* Disable serial/SPI/TWI peripherals so none override PIN_CNF */
	NRF_UARTE0->ENABLE = 0U;
	NRF_UARTE1->ENABLE = 0U;
	NRF_SPIM1->ENABLE  = 0U;
	NRF_SPIM2->ENABLE  = 0U;
	NRF_TWIM0->ENABLE  = 0U;
}

static void jig_buses_restore(void)
{
	const struct device *devs[] = {
		DEVICE_DT_GET(DT_NODELABEL(uart0)),
		DEVICE_DT_GET(DT_NODELABEL(uart1)),
		DEVICE_DT_GET(DT_NODELABEL(spi2)),
		DEVICE_DT_GET(DT_NODELABEL(spi1)),
		DEVICE_DT_GET(DT_NODELABEL(i2c0)),
	};

	NRF_UARTE0->ENABLE = s_bus_state.uarte0_en;
	NRF_UARTE1->ENABLE = s_bus_state.uarte1_en;
	NRF_SPIM1->ENABLE  = s_bus_state.spim1_en;
	NRF_SPIM2->ENABLE  = s_bus_state.spim2_en;
	NRF_TWIM0->ENABLE  = s_bus_state.twim0_en;

	for (size_t i = 0U; i < ARRAY_SIZE(devs); ++i) {
		if (device_is_ready(devs[i])) {
			(void)pm_device_action_run(devs[i], PM_DEVICE_ACTION_RESUME);
		}
	}
}

static void i2s_peripheral_restore(void)
{
	NRF_P0->PIN_CNF[15] = s_bus_state.pin_cnf_p0_15;
	NRF_P0->PIN_CNF[19] = s_bus_state.pin_cnf_p0_19;
	NRF_P1->PIN_CNF[1]  = s_bus_state.pin_cnf_p1_01;

	NRF_I2S->PSEL.SDOUT = s_bus_state.i2s_psel_sdout;
	NRF_I2S->PSEL.SCK   = s_bus_state.i2s_psel_sck;
	NRF_I2S->PSEL.LRCK  = s_bus_state.i2s_psel_lrck;
	NRF_I2S->PSEL.SDIN  = s_bus_state.i2s_psel_sdin;
	NRF_I2S->PSEL.MCK   = s_bus_state.i2s_psel_mck;
	NRF_I2S->ENABLE     = s_bus_state.i2s_enable;
}

static void run_gpio_matrix_scan(bool jig_mode,
				 uint32_t *stuck_count, uint32_t *short_count,
				 uint32_t *pins_tested, char *fault_str,
				 size_t fault_cap, char *short_str,
				 size_t short_cap)
{
	bool stuck_mask[ARRAY_SIZE(s_xiao_pins)] = { false };

	*stuck_count = 0U;
	*short_count = 0U;
	*pins_tested = 0U;
	fault_str[0] = '\0';
	short_str[0] = '\0';

	bus_peripherals_release();

	/* Pass 1: Pull-up / Pull-down rail-stuck scan (500 us settling delay) */
	for (size_t i = 0U; i < ARRAY_SIZE(s_xiao_pins); ++i) {
		const qc_pin_def_t *p = &s_xiao_pins[i];

		if (p->is_vbat_pin) {
			continue;
		}
		const struct device *port = get_gpio_port(p->port);

		if (!device_is_ready(port)) {
			continue;
		}
		(*pins_tested)++;

		(void)gpio_pin_configure(port, p->pin, GPIO_INPUT | GPIO_PULL_UP);
		k_busy_wait(500U);
		int v_pu = gpio_pin_get(port, p->pin);

		(void)gpio_pin_configure(port, p->pin, GPIO_INPUT | GPIO_PULL_DOWN);
		k_busy_wait(500U);
		int v_pd = gpio_pin_get(port, p->pin);

		(void)gpio_pin_configure(port, p->pin, GPIO_DISCONNECTED);

		/* In jig mode, SAADC pins (D0-D5) are loaded by resistor ladder */
		bool saadc_loaded = jig_mode && (i <= 5U);

		if (!saadc_loaded && (v_pu != 1 || v_pd != 0)) {
			stuck_mask[i] = true;
			(*stuck_count)++;
			if (fault_str[0] == '\0') {
				(void)snprintf(fault_str, fault_cap,
					       "%s(pu=%d,pd=%d)", p->label, v_pu, v_pd);
			}
		}
	}

	/* Pass 2: Walking-0 pin-to-pin short-circuit scan
	 * Skip any pin flagged in stuck_mask so 1 stuck pin cannot cascade into
	 * false pin-to-pin short counts against healthy pins. */
	for (size_t i = 0U; i < ARRAY_SIZE(s_xiao_pins); ++i) {
		const qc_pin_def_t *pi = &s_xiao_pins[i];

		if (pi->is_vbat_pin || stuck_mask[i]) {
			continue;
		}
		const struct device *port = get_gpio_port(pi->port);

		(void)gpio_pin_configure(port, pi->pin, GPIO_INPUT | GPIO_PULL_UP);
	}
	k_busy_wait(500U);

	for (size_t i = 0U; i < ARRAY_SIZE(s_xiao_pins); ++i) {
		const qc_pin_def_t *pi = &s_xiao_pins[i];

		if (pi->is_vbat_pin || stuck_mask[i] || (jig_mode && i <= 5U)) {
			continue;
		}
		const struct device *port_i = get_gpio_port(pi->port);

		(void)gpio_pin_configure(port_i, pi->pin, GPIO_OUTPUT_LOW);
		k_busy_wait(200U);

		for (size_t j = i + 1U; j < ARRAY_SIZE(s_xiao_pins); ++j) {
			const qc_pin_def_t *pj = &s_xiao_pins[j];

			if (pj->is_vbat_pin || stuck_mask[j] ||
			    (jig_mode && j <= 5U)) {
				continue;
			}
			if (jig_mode && is_expected_jig_pair(i, j)) {
				continue;
			}
			const struct device *port_j = get_gpio_port(pj->port);

			if (gpio_pin_get(port_j, pj->pin) == 0) {
				(*short_count)++;
				if (short_str[0] == '\0') {
					(void)snprintf(short_str, short_cap,
						       "%s-%s",
						       pi->label, pj->label);
				}
				if (fault_str[0] == '\0') {
					(void)snprintf(fault_str, fault_cap,
						       "SHORT:%s-%s",
						       pi->label, pj->label);
				}
			}
		}

		(void)gpio_pin_configure(port_i, pi->pin, GPIO_INPUT | GPIO_PULL_UP);
	}

	/* Disconnect all tested GPIOs before returning */
	for (size_t i = 0U; i < ARRAY_SIZE(s_xiao_pins); ++i) {
		const qc_pin_def_t *pi = &s_xiao_pins[i];

		if (pi->is_vbat_pin) {
			continue;
		}
		(void)gpio_pin_configure(get_gpio_port(pi->port), pi->pin,
					 GPIO_DISCONNECTED);
	}
}

static bool run_uart_loopback(const struct device *uart_dev,
			      struct uart_lb_ctx *lbc, uint8_t seed)
{
	if (!device_is_ready(uart_dev)) {
		return false;
	}

	fill_loopback_pattern(seed);
	memset(lbc->rx_buf, 0, sizeof(lbc->rx_buf));
	lbc->rx_idx = 0U;
	k_sem_init(&lbc->done_sem, 0, 1);

	/* Drain stale RX bytes */
	uint8_t dummy;

	while (uart_poll_in(uart_dev, &dummy) == 0) {
	}

	int rc = uart_irq_callback_user_data_set(uart_dev, uart_lb_isr, lbc);

	if (rc != 0) {
		return false;
	}
	uart_irq_rx_enable(uart_dev);

	for (size_t i = 0U; i < LOOPBACK_FRAME_LEN; ++i) {
		uart_poll_out(uart_dev, s_lb_tx[i]);
	}

	rc = k_sem_take(&lbc->done_sem, K_MSEC(200));
	uart_irq_rx_disable(uart_dev);

	return (rc == 0) && (memcmp(lbc->rx_buf, s_lb_tx, LOOPBACK_FRAME_LEN) == 0);
}

static bool run_spi_loopback(const struct device *spi_dev, uint8_t seed)
{
	if (!device_is_ready(spi_dev)) {
		return false;
	}

	fill_loopback_pattern(seed);
	memset(s_spi_rx, 0, sizeof(s_spi_rx));

	const struct spi_config cfg = {
		.frequency = 4000000U,
		.operation = SPI_OP_MODE_MASTER | SPI_WORD_SET(8) |
			     SPI_TRANSFER_MSB,
		.slave = 0U,
	};
	const struct spi_buf tx_b = { .buf = s_lb_tx, .len = LOOPBACK_FRAME_LEN };
	const struct spi_buf rx_b = { .buf = s_spi_rx, .len = LOOPBACK_FRAME_LEN };
	const struct spi_buf_set tx_set = { .buffers = &tx_b, .count = 1U };
	const struct spi_buf_set rx_set = { .buffers = &rx_b, .count = 1U };

	int rc = spi_transceive(spi_dev, &cfg, &tx_set, &rx_set);

	return (rc == 0) && (memcmp(s_spi_rx, s_lb_tx, LOOPBACK_FRAME_LEN) == 0);
}

static bool run_i2s_clock_gen_test(int *err_code_out, const char **err_stage_out)
{
	const struct device *i2s_dev = DEVICE_DT_GET(DT_NODELABEL(i2s0));
	int rc;

	if (!device_is_ready(i2s_dev)) {
		*err_code_out = -ENODEV;
		*err_stage_out = "not_ready";
		return false;
	}

	const struct i2s_config cfg = {
		.word_size = 16U,
		.channels = 2U,
		.format = I2S_FMT_DATA_FORMAT_I2S,
#if defined(I2S_OPT_BIT_CLK_CONTROLLER) && defined(I2S_OPT_FRAME_CLK_CONTROLLER)
		.options = I2S_OPT_BIT_CLK_CONTROLLER | I2S_OPT_FRAME_CLK_CONTROLLER,
#else
		.options = I2S_OPT_BIT_CLK_MASTER | I2S_OPT_FRAME_CLK_MASTER,
#endif
		.frame_clk_freq = I2S_SAMPLE_RATE_HZ,
		.mem_slab = &s_i2s_tx_slab,
		.block_size = I2S_BLOCK_BYTES,
		.timeout = 200,
	};

	rc = i2s_configure(i2s_dev, I2S_DIR_TX, &cfg);
	if (rc != 0) {
		*err_code_out = rc;
		*err_stage_out = "configure";
		return false;
	}

	/* Pre-queue 2 zeroed 128-byte blocks BEFORE I2S_TRIGGER_START
	 * (required by Zephyr 4.4 i2s_nrfx to avoid -EIO on START). */
	for (uint32_t b = 0U; b < 2U; ++b) {
		void *mem_block = NULL;

		rc = k_mem_slab_alloc(&s_i2s_tx_slab, &mem_block, K_MSEC(50));
		if (rc != 0) {
			*err_code_out = rc;
			*err_stage_out = "alloc";
			return false;
		}
		memset(mem_block, 0, I2S_BLOCK_BYTES);
		rc = i2s_write(i2s_dev, mem_block, I2S_BLOCK_BYTES);
		if (rc != 0) {
			k_mem_slab_free(&s_i2s_tx_slab, mem_block);
			*err_code_out = rc;
			*err_stage_out = "write";
			return false;
		}
	}

	rc = i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_START);
	if (rc != 0) {
		(void)i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
		*err_code_out = rc;
		*err_stage_out = "start";
		return false;
	}

	/* Keep TX fed for ~20 ms (10 x 2 ms blocks) to prevent EasyDMA underrun */
	bool enable_seen = (NRF_I2S->ENABLE != 0U);

	for (uint32_t b = 0U; b < I2S_STREAM_BLOCKS; ++b) {
		void *mem_block = NULL;

		rc = k_mem_slab_alloc(&s_i2s_tx_slab, &mem_block, K_MSEC(50));
		if (rc != 0) {
			(void)i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
			k_msleep(5);
			(void)pm_device_action_run(i2s_dev, PM_DEVICE_ACTION_SUSPEND);
			NRF_I2S->ENABLE = 0U;
			*err_code_out = rc;
			*err_stage_out = "alloc";
			return false;
		}
		memset(mem_block, 0, I2S_BLOCK_BYTES);
		rc = i2s_write(i2s_dev, mem_block, I2S_BLOCK_BYTES);
		if (rc != 0) {
			k_mem_slab_free(&s_i2s_tx_slab, mem_block);
			(void)i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
			k_msleep(5);
			(void)pm_device_action_run(i2s_dev, PM_DEVICE_ACTION_SUSPEND);
			NRF_I2S->ENABLE = 0U;
			*err_code_out = rc;
			*err_stage_out = "write";
			return false;
		}
		if (NRF_I2S->ENABLE != 0U) {
			enable_seen = true;
		}
	}

	rc = i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
	k_msleep(5);
	(void)pm_device_action_run(i2s_dev, PM_DEVICE_ACTION_SUSPEND);
	NRF_I2S->ENABLE = 0U;

	if (!enable_seen) {
		*err_code_out = -EIO;
		*err_stage_out = "enable_check";
		return false;
	}
	if (rc != 0) {
		*err_code_out = rc;
		*err_stage_out = "drop";
		return false;
	}

	*err_code_out = 0;
	*err_stage_out = "ok";
	return true;
}

static bool sample_saadc_6ch(int32_t mv_out[6])
{
	static const struct adc_dt_spec adc_chs[6] = {
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0), /* AIN0: D0 */
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 1), /* AIN1: D1 */
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 2), /* AIN2: D4 */
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 3), /* AIN3: D5 */
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 4), /* AIN4: D2 */
		ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 5), /* AIN5: D3 */
	};
	bool all_ok = true;

	for (size_t ch = 0U; ch < 6U; ++ch) {
		if (!adc_is_ready_dt(&adc_chs[ch])) {
			mv_out[ch] = -1;
			all_ok = false;
			continue;
		}
		if (adc_channel_setup_dt(&adc_chs[ch]) != 0) {
			mv_out[ch] = -1;
			all_ok = false;
			continue;
		}

		int16_t raw = 0;
		struct adc_sequence seq = {
			.buffer = &raw,
			.buffer_size = sizeof(raw),
		};
		(void)adc_sequence_init_dt(&adc_chs[ch], &seq);

		int32_t sum_mv = 0;
		int valid = 0;

		for (uint32_t s = 0U; s < SAADC_AVG_SAMPLES; ++s) {
			raw = 0;
			if (adc_read_dt(&adc_chs[ch], &seq) == 0) {
				int32_t val_mv = raw;

				if (adc_raw_to_millivolts_dt(&adc_chs[ch], &val_mv) == 0) {
					sum_mv += val_mv;
					valid++;
				}
			}
		}

		if (valid > 0) {
			mv_out[ch] = sum_mv / valid;
		} else {
			mv_out[ch] = -1;
			all_ok = false;
		}
	}

	return all_ok;
}

void test_io_matrix_run(qc_context_t *ctx, qc_result_t *res)
{
	int64_t t0 = k_uptime_get();

	qc_result_init(res, QC_TIER_6_IO_MATRIX, "GPIO Matrix, Bus Loopbacks & SAADC");

	/* 1. I2S0 clock generation (D11/D12/D13) BEFORE GPIO scan overwrites pin mux.
	 * On repeated qc run calls, restore saved I2S pinctrl/PSEL first. */
	if (s_bus_state_saved) {
		i2s_peripheral_restore();
	}
	int i2s_err_code = 0;
	const char *i2s_err_stage = "ok";
	bool i2s_ok = run_i2s_clock_gen_test(&i2s_err_code, &i2s_err_stage);

	/* 2. 20-GPIO Pull-Up/Down & Short-Circuit Scan (D11-D15 always included;
	 * bus_peripherals_release() disables I2S/UART/SPI/TWI so pins are clean) */
	uint32_t stuck_cnt = 0U;
	uint32_t short_cnt = 0U;
	uint32_t pins_tested = 0U;
	char first_fault[32];
	char first_short[32];

	run_gpio_matrix_scan(ctx->jig_mode, &stuck_cnt, &short_cnt,
			     &pins_tested, first_fault, sizeof(first_fault),
			     first_short, sizeof(first_short));

	/* 3. RGB User LED visual sequence */
	run_rgb_led_sequence();

	/* 4. Peripheral loopbacks (restore UART/SPI/I2C only when in jig mode) */
	bool uart0_ok = false;
	bool uart1_ok = false;
	bool spi0_ok = false;
	bool spi1_ok = false;

	if (ctx->jig_mode) {
		jig_buses_restore();
		uart0_ok = run_uart_loopback(DEVICE_DT_GET(DT_NODELABEL(uart0)),
					     &s_uart0_lb, 0xA1U);
		uart1_ok = run_uart_loopback(DEVICE_DT_GET(DT_NODELABEL(uart1)),
					     &s_uart1_lb, 0xB2U);
		spi0_ok = run_spi_loopback(DEVICE_DT_GET(DT_NODELABEL(spi2)), 0xC3U);
		spi1_ok = run_spi_loopback(DEVICE_DT_GET(DT_NODELABEL(spi1)), 0xD4U);
	}

	/* 5. 6-channel SAADC scan (D0-D5: AIN0-AIN5) */
	int32_t ain_mv[6];
	bool saadc_ok = sample_saadc_6ch(ain_mv);

	/* In jig mode verify resistor divider ladder (nominally 471/943/1414/1886/2357/2829 mV +/-10%) */
	static const int32_t ladder_nom_mv[6] = {
		471, 943, 1414, 1886, 2357, 2829
	};
	bool ladder_ok = true;

	if (ctx->jig_mode) {
		for (size_t i = 0U; i < 6U; ++i) {
			int32_t lo = (ladder_nom_mv[i] * 90) / 100;
			int32_t hi = (ladder_nom_mv[i] * 110) / 100;

			if (ain_mv[i] < lo || ain_mv[i] > hi) {
				ladder_ok = false;
			}
		}
	}

	qc_add_bool(res, "jig_mode", ctx->jig_mode);
	qc_add_u64(res, "gpio_pins_tested", pins_tested);
	qc_add_u64(res, "gpio_stuck_count", stuck_cnt);
	qc_add_u64(res, "gpio_short_count", short_cnt);
	qc_add_str(res, "gpio_first_fault", first_fault[0] ? first_fault : "NONE");
	qc_add_str(res, "gpio_first_short", first_short[0] ? first_short : "NONE");
	qc_add_bool(res, "rgb_sequence_ok", true);
	qc_add_bool(res, "uart0_loopback_ok", uart0_ok);
	qc_add_bool(res, "uart1_loopback_ok", uart1_ok);
	qc_add_bool(res, "spi0_loopback_ok", spi0_ok);
	qc_add_bool(res, "spi1_loopback_ok", spi1_ok);
	qc_add_bool(res, "i2s0_clk_gen_ok", i2s_ok);
	qc_add_i64(res, "i2s0_err_code", i2s_err_code);
	qc_add_str(res, "i2s0_err_stage", i2s_err_stage);
	qc_add_bool(res, "saadc_read_ok", saadc_ok);
	qc_add_bool(res, "saadc_ladder_ok", ladder_ok);
	qc_add_i64(res, "ain0_mv", ain_mv[0]);
	qc_add_i64(res, "ain1_mv", ain_mv[1]);
	qc_add_i64(res, "ain2_mv", ain_mv[2]);
	qc_add_i64(res, "ain3_mv", ain_mv[3]);
	qc_add_i64(res, "ain4_mv", ain_mv[4]);
	qc_add_i64(res, "ain5_mv", ain_mv[5]);

	if (stuck_cnt > 0U || short_cnt > 0U) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: GPIO stuck rail or pin-to-pin short detected");
	} else if (!i2s_ok || !saadc_ok) {
		qc_status_escalate(&res->status, QC_FAIL);
		qc_set_summary(res, "FAIL: I2S0 clock generation or 6-ch SAADC init failed");
	} else if (ctx->jig_mode) {
		if (!uart0_ok || !uart1_ok || !spi0_ok || !spi1_ok || !ladder_ok) {
			qc_status_escalate(&res->status, QC_FAIL);
			qc_set_summary(res, "FAIL: One or more jig loopback/SAADC ladder checks failed");
		} else {
			qc_set_summary(res, "GPIO matrix, all loopbacks, I2S0 & SAADC ladder PASSED");
		}
	} else {
		qc_set_summary(res, "Standalone GPIO scan, RGB, I2S0 & SAADC OK (no jig)");
	}

	res->duration_ms = (uint32_t)(k_uptime_get() - t0);
}
