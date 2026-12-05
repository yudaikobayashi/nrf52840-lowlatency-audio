/* TX: USB audio (48 kHz, 16 bit stereo) -> NICAM-style companding -> ESB. */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_audio.h>
#include <string.h>
#include <esb.h>

#include "link.h"
#include "board_util.h"

LOG_MODULE_REGISTER(tx, LOG_LEVEL_INF);

#define USB_FRAMES 48 /* 1 ms */
#define USB_BYTES  (USB_FRAMES * LINK_CHANNELS * sizeof(int16_t))

static atomic_t n_usb, n_sent, n_fail, n_full, n_retx, n_usb_late, n_tx_late;

static void data_received(const struct device *dev, struct net_buf *buf,
			  size_t size)
{
	ARG_UNUSED(dev);
	if (!buf) {
		return;
	}
	static uint32_t t_prev;
	uint32_t t = k_cycle_get_32();

	if (k_cyc_to_us_floor32(t - t_prev) > 1250) {
		atomic_inc(&n_usb_late);
	}
	t_prev = t;
	if (size == USB_BYTES) {
		/* encode and hand to the radio right here: no thread hop */
		static struct esb_payload pl = {.pipe = 0, .noack = false,
						.length = LINK_PAYLOAD};
		static uint16_t seq;
		struct link_hdr h = {.seq = seq++};

		memcpy(pl.data, &h, sizeof(h));
		nicam_encode((const int16_t *)buf->data, LINK_FRAMES,
			     pl.data + sizeof(h));
		atomic_inc(&n_usb);
		if (esb_write_payload(&pl)) {
			atomic_inc(&n_full);
		}
	}
	net_buf_unref(buf);
}

static const struct usb_audio_ops hp_ops = {
	.data_received_cb = data_received,
};

static void esb_handler(const struct esb_evt *evt)
{
	switch (evt->evt_id) {
	case ESB_EVENT_TX_SUCCESS:
		atomic_inc(&n_sent);
		{
			static uint32_t t_prev;
			uint32_t t = k_cycle_get_32();

			if (k_cyc_to_us_floor32(t - t_prev) > 1250) {
				atomic_inc(&n_tx_late);
			}
			t_prev = t;
		}
		if (evt->tx_attempts > 1) {
			atomic_add(&n_retx, evt->tx_attempts - 1);
		}
		break;
	case ESB_EVENT_TX_FAILED:
		/* the failed packet stays in the FIFO: drop it, keep going */
		atomic_inc(&n_fail);
		esb_pop_tx();
		esb_start_tx();
		break;
	default:
		break;
	}
}

static int radio_init(void)
{
	struct esb_config cfg = ESB_DEFAULT_CONFIG;

	cfg.protocol = ESB_PROTOCOL_ESB_DPL;
	cfg.mode = ESB_MODE_PTX;
	cfg.bitrate = ESB_BITRATE_2MBPS;
	cfg.event_handler = esb_handler;
	cfg.retransmit_count = 2;
	cfg.retransmit_delay = 450; /* from end of TX; ESB minimum is 435 us */
	cfg.tx_mode = ESB_TXMODE_AUTO;
	cfg.use_fast_ramp_up = true;
	cfg.tx_output_power = 0;

	int err = esb_init(&cfg);

	return err ? err : link_esb_common();
}

int main(void)
{
	const struct device *hp = DEVICE_DT_GET_ONE(usb_audio_hp);
	int64_t t_stat = k_uptime_get();

	usb_audio_register(hp, &hp_ops);
	int uerr = usb_enable(NULL);

	uf2_touch_init();
	k_msleep(2000); /* let the host open the port before logging */
	LOG_INF("usb_enable %d", uerr);
	LOG_INF("hfclk %d", hfclk_start());
	LOG_INF("esb %d", radio_init());

	for (;;) {
		k_msleep(100);
		if (k_uptime_get() - t_stat >= 2000) {
			t_stat += 2000;
			LOG_INF("usb %ld (late %ld)  sent %ld (late %ld)  retx %ld  fail %ld  full %ld",
				atomic_clear(&n_usb), atomic_clear(&n_usb_late),
				atomic_clear(&n_sent), atomic_clear(&n_tx_late),
				atomic_clear(&n_retx), atomic_clear(&n_fail),
				atomic_clear(&n_full));
		}
	}
}
