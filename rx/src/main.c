/* RX: ESB -> NICAM-style decode -> rate matching -> I2S (PCM5102A). */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/usb/usb_device.h>
#include <string.h>
#include <esb.h>

#include "link.h"
#include "board_util.h"

LOG_MODULE_REGISTER(rx, LOG_LEVEL_INF);

/* ---- decoded sample FIFO (stereo frames) ---- */
#define FIFO_FRAMES 4096 /* power of two, ~85 ms */
#define FIFO_MASK   (FIFO_FRAMES - 1)
static int16_t fifo[FIFO_FRAMES][LINK_CHANNELS];
static volatile uint32_t wr; /* written by the ESB handler */
static uint32_t rd_int;      /* integer read position (I2S thread) */
static float rd_frac;

/* ---- output ---- */
#define OUT_FRAMES   16 /* 0.33 ms; 4 blocks in flight */
#define OUT_BYTES    (OUT_FRAMES * LINK_CHANNELS * sizeof(int16_t))
#define OUT_BLOCKS   4
K_MEM_SLAB_DEFINE_STATIC(out_slab, OUT_BYTES, OUT_BLOCKS, 4);

/* volume as Q15 gain; 32768 = 0 dB */
static volatile int32_t gain_q15 = 32768;

static atomic_t n_pkt, n_lost, n_under, n_over;
static volatile uint32_t gap_max_us, gap_late; /* arrival jitter stats */
static float min_avg;
static uint16_t last_seq;
static bool have_seq;

static void push_silence(uint32_t frames)
{
	uint32_t w = wr;

	for (uint32_t i = 0; i < frames; i++, w++) {
		fifo[w & FIFO_MASK][0] = 0;
		fifo[w & FIFO_MASK][1] = 0;
	}
	wr = w;
}

static void on_packet(const struct esb_payload *pl)
{
	struct link_hdr h;
	int16_t tmp[LINK_FRAMES][LINK_CHANNELS];

	if (pl->length != LINK_PAYLOAD) {
		return;
	}
	memcpy(&h, pl->data, sizeof(h));
	if (have_seq) {
		uint16_t gap = (uint16_t)(h.seq - last_seq);

		if (gap == 0 || gap > 0x8000) {
			return; /* duplicate or old */
		}
		if (gap > 1) {
			uint16_t miss = MIN(gap - 1, 8);

			atomic_add(&n_lost, gap - 1);
			push_silence(miss * LINK_FRAMES);
		}
	}
	last_seq = h.seq;
	have_seq = true;

	nicam_decode(pl->data + sizeof(h), LINK_FRAMES, &tmp[0][0]);

	uint32_t w = wr;

	for (int i = 0; i < LINK_FRAMES; i++, w++) {
		fifo[w & FIFO_MASK][0] = tmp[i][0];
		fifo[w & FIFO_MASK][1] = tmp[i][1];
	}
	wr = w;
	atomic_inc(&n_pkt);

	static uint32_t t_prev;
	uint32_t t = k_cycle_get_32();
	uint32_t us = k_cyc_to_us_floor32(t - t_prev);

	t_prev = t;
	if (us < 100000) {
		gap_max_us = MAX(gap_max_us, us);
		if (us > 1250) {
			gap_late++;
		}
	}
}

static void esb_handler(const struct esb_evt *evt)
{
	static struct esb_payload pl;

	if (evt->evt_id == ESB_EVENT_RX_RECEIVED) {
		while (esb_read_rx_payload(&pl) == 0) {
			on_packet(&pl);
		}
	}
}

static int radio_init(void)
{
	struct esb_config cfg = ESB_DEFAULT_CONFIG;

	cfg.protocol = ESB_PROTOCOL_ESB_DPL;
	cfg.mode = ESB_MODE_PRX;
	cfg.bitrate = ESB_BITRATE_2MBPS;
	cfg.event_handler = esb_handler;
	cfg.use_fast_ramp_up = true;

	int err = esb_init(&cfg);

	if (!err) {
		err = link_esb_common();
	}
	if (!err) {
		err = esb_start_rx();
	}
	return err;
}

/* ---- rate matching: cubic interpolation, step steered by the FIFO's
 * minimum fill (packets arrive in bursts; the trough is what underruns) ---- */
static float step_base = 48000.0f / 47619.05f; /* 32MHz/21/32 */
static float integ;
static bool playing;

#define NEED       (OUT_FRAMES * 1.01f + 3.0f) /* frames one block reads */
#define MARGIN     64.0f                         /* jitter reserve: late packets up to ~1.3 ms seen */
#define TARGET_MIN (NEED + MARGIN)
#define WIN        24                            /* blocks per window, 16 ms */

static void fill_block(int16_t *out)
{
	static float wmin = 1e9f;
	static int nwin;
	static float step;
	uint32_t w = wr;
	/* signed: the reader may have passed the writer */
	float fill = (float)(int32_t)(w - rd_int) - rd_frac;

	if (!playing) {
		if (fill >= TARGET_MIN + LINK_FRAMES / 2) {
			playing = true;
			if (fill > TARGET_MIN + 3 * LINK_FRAMES) {
				/* stale read position after a pause: jump */
				rd_int = w - (uint32_t)(TARGET_MIN + LINK_FRAMES);
				rd_frac = 0;
			}
			min_avg = TARGET_MIN;
			wmin = 1e9f;
			nwin = -WIN; /* let one window pass before steering again */
			step = step_base * (1.0f + integ);
		} else {
			memset(out, 0, OUT_BYTES);
			return;
		}
	}
	if (fill < NEED) {
		atomic_inc(&n_under);
		playing = false;
		memset(out, 0, OUT_BYTES);
		return;
	}
	if (fill > FIFO_FRAMES - 512) {
		atomic_inc(&n_over);
		rd_int = w - (uint32_t)(TARGET_MIN + LINK_FRAMES);
		rd_frac = 0;
	}

	if (nwin >= 0) {
		wmin = MIN(wmin, fill);
	}
	if (++nwin == WIN) {
		min_avg += 0.2f * (wmin - min_avg);
		float err = (min_avg - TARGET_MIN) / 64.0f;

		integ += err * 2e-6f;
		integ = CLAMP(integ, -0.002f, 0.002f);
		step = step_base * (1.0f + 1e-3f * err + integ);
		wmin = 1e9f;
		nwin = 0;
	}
	int32_t g = gain_q15;

	for (int i = 0; i < OUT_FRAMES; i++) {
		const int16_t *p0 = fifo[(rd_int - 1) & FIFO_MASK];
		const int16_t *p1 = fifo[rd_int & FIFO_MASK];
		const int16_t *p2 = fifo[(rd_int + 1) & FIFO_MASK];
		const int16_t *p3 = fifo[(rd_int + 2) & FIFO_MASK];
		float t = rd_frac;

		for (int c = 0; c < LINK_CHANNELS; c++) {
			/* 4-point cubic Hermite (Catmull-Rom) */
			float c0 = p1[c];
			float c1 = 0.5f * (p2[c] - p0[c]);
			float c2 = p0[c] - 2.5f * p1[c] + 2.0f * p2[c] - 0.5f * p3[c];
			float c3 = 0.5f * (p3[c] - p0[c]) + 1.5f * (p1[c] - p2[c]);
			float v = ((c3 * t + c2) * t + c1) * t + c0;
			int32_t s = ((int32_t)v * g) >> 15;

			out[i * LINK_CHANNELS + c] = CLAMP(s, -32768, 32767);
		}
		rd_frac += step;
		while (rd_frac >= 1.0f) {
			rd_frac -= 1.0f;
			rd_int++;
		}
	}
}

static const struct gpio_dt_spec ext_power = {
	.port = DEVICE_DT_GET(DT_NODELABEL(gpio0)), .pin = 13,
	.dt_flags = GPIO_ACTIVE_HIGH};
static const struct gpio_dt_spec led = {
	.port = DEVICE_DT_GET(DT_NODELABEL(gpio0)), .pin = 15,
	.dt_flags = GPIO_ACTIVE_HIGH};

int main(void)
{
	const struct device *i2s = DEVICE_DT_GET(DT_NODELABEL(i2s0));
	struct i2s_config cfg = {
		.word_size = 16,
		.channels = 2,
		.format = I2S_FMT_DATA_FORMAT_I2S,
		.options = I2S_OPT_BIT_CLK_MASTER | I2S_OPT_FRAME_CLK_MASTER,
		.frame_clk_freq = 48000,
		.mem_slab = &out_slab,
		.block_size = OUT_BYTES,
		.timeout = 100,
	};
	int64_t t_stat = k_uptime_get();
	int primed = 0;

	/* SuperMini / nice!nano: P0.13 switches the VCC pin */
	gpio_pin_configure_dt(&ext_power, GPIO_OUTPUT_ACTIVE);
	gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);

	usb_enable(NULL);
	uf2_touch_init();
	hfclk_start();

	if (radio_init()) {
		LOG_ERR("esb init failed");
	}
	if (i2s_configure(i2s, I2S_DIR_TX, &cfg)) {
		LOG_ERR("i2s configure failed");
		return 0;
	}

	for (;;) {
		void *blk;

		if (k_mem_slab_alloc(&out_slab, &blk, K_MSEC(100)) == 0) {
			fill_block(blk);
			int werr = i2s_write(i2s, blk, OUT_BYTES);

			if (werr) {
				k_mem_slab_free(&out_slab, blk);
				LOG_ERR("i2s_write %d (primed %d)", werr, primed);
				/* recover: stop, let the driver finish, reconfigure */
				i2s_trigger(i2s, I2S_DIR_TX, I2S_TRIGGER_DROP);
				k_msleep(50);
				i2s_configure(i2s, I2S_DIR_TX, &cfg);
				primed = 0;
				continue;
			}
			if (++primed == 2) {
				int terr = i2s_trigger(i2s, I2S_DIR_TX, I2S_TRIGGER_START);

				LOG_INF("i2s start %d", terr);
			}
		}

		if (k_uptime_get() - t_stat >= 10000) {
			t_stat += 10000;
			long pk = atomic_clear(&n_pkt);

			gpio_pin_set_dt(&led, pk > 0);
			LOG_INF("pkt %ld lost %ld under %ld over %ld minfill %d gapmax %u late %u step %d ppm",
				pk, atomic_clear(&n_lost), atomic_clear(&n_under),
				atomic_clear(&n_over), (int)min_avg, gap_max_us, gap_late,
				(int)(integ * 1e6f));
			gap_max_us = 0;
			gap_late = 0;
		}
	}
}
