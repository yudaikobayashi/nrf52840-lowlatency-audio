/* HF clock start and "touch 1200 baud to enter the UF2 bootloader". */
#pragma once
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/drivers/uart/cdc_acm.h>
#include <nrf.h>
#include <hal/nrf_clock.h>

/* Adafruit nRF52 bootloader: GPREGRET value that boots into UF2 mode. */
#define DFU_MAGIC_UF2_RESET 0x57

static inline int hfclk_start(void)
{
	struct onoff_manager *mgr =
		z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF);
	static struct onoff_client cli; /* the request stays alive forever */
	int err;

	if (!mgr) {
		return -ENXIO;
	}
	sys_notify_init_spinwait(&cli.notify);
	err = onoff_request(mgr, &cli);
	if (err < 0) {
		return err;
	}
	/* sleep while waiting: the completion is delivered by a lower-priority context */
	for (int i = 0; i < 200; i++) {
		nrf_clock_hfclk_t src;

		if (nrf_clock_is_running(NRF_CLOCK, NRF_CLOCK_DOMAIN_HFCLK, &src) &&
		    src == NRF_CLOCK_HFCLK_HIGH_ACCURACY) {
			return 0;
		}
		k_msleep(1);
	}
	return -ETIMEDOUT;
}

static void uf2_reset_work_fn(struct k_work *w)
{
	ARG_UNUSED(w);
	k_msleep(50);
	NRF_POWER->GPREGRET = DFU_MAGIC_UF2_RESET;
	NVIC_SystemReset();
}

static K_WORK_DEFINE(uf2_reset_work, uf2_reset_work_fn);

static void dte_rate_cb(const struct device *dev, uint32_t rate)
{
	ARG_UNUSED(dev);
	if (rate == 1200) {
		k_work_submit(&uf2_reset_work);
	}
}

static inline void uf2_touch_init(void)
{
	const struct device *acm = DEVICE_DT_GET(DT_NODELABEL(usb_cdc_acm_uart));

	if (device_is_ready(acm)) {
		cdc_acm_dte_rate_callback_set(acm, dte_rate_cb);
	}
}
