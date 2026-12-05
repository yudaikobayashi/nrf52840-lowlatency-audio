#include "nicam.h"

#define MANT_MAX ((1 << (NICAM_BITS - 1)) - 1) /* 511 */
#define MANT_MIN (-(1 << (NICAM_BITS - 1)))    /* -512 */
#define MASK     ((1u << NICAM_BITS) - 1)

/* Layout: all shift nibbles first (one per channel-block, block-major,
 * L then R), then all mantissas as a little-endian 10-bit stream in
 * interleaved sample order.
 */

static int pick_shift(const int16_t *in, int ch, int first)
{
	int peak = 0;

	for (int i = 0; i < NICAM_BLOCK; i++) {
		int v = in[(first + i) * 2 + ch];

		v = v < 0 ? -v - 1 : v; /* -32768 -> 32767 */
		if (v > peak) {
			peak = v;
		}
	}
	int s = 0;

	/* leave headroom for rounding */
	while (s < 6 && (peak >> s) > MANT_MAX - 1) {
		s++;
	}
	return s;
}

void nicam_encode(const int16_t *in, int frames, uint8_t *out)
{
	int nblk = frames / NICAM_BLOCK;
	int shift[2 * 16];
	uint8_t *p = out;

	for (int b = 0; b < nblk; b++) {
		for (int c = 0; c < 2; c++) {
			shift[b * 2 + c] = pick_shift(in, c, b * NICAM_BLOCK);
		}
	}
	for (int k = 0; k < nblk * 2; k += 2) {
		*p++ = shift[k] | (k + 1 < nblk * 2 ? shift[k + 1] << 4 : 0);
	}

	uint32_t acc = 0;
	int nacc = 0;

	for (int i = 0; i < frames * 2; i++) {
		int s = shift[(i / 2 / NICAM_BLOCK) * 2 + (i & 1)];
		int v = in[i];
		int m = s ? (v + (1 << (s - 1))) >> s : v;

		m = m > MANT_MAX ? MANT_MAX : (m < MANT_MIN ? MANT_MIN : m);
		acc |= ((uint32_t)m & MASK) << nacc;
		nacc += NICAM_BITS;
		while (nacc >= 8) {
			*p++ = acc & 0xff;
			acc >>= 8;
			nacc -= 8;
		}
	}
	if (nacc) {
		*p++ = acc & 0xff;
	}
}

void nicam_decode(const uint8_t *in, int frames, int16_t *out)
{
	int nblk = frames / NICAM_BLOCK;
	int shift[2 * 16];
	const uint8_t *p = in;

	for (int k = 0; k < nblk * 2; k += 2) {
		shift[k] = *p & 0x0f;
		if (k + 1 < nblk * 2) {
			shift[k + 1] = *p >> 4;
		}
		p++;
	}

	uint32_t acc = 0;
	int nacc = 0;

	for (int i = 0; i < frames * 2; i++) {
		while (nacc < NICAM_BITS) {
			acc |= (uint32_t)(*p++) << nacc;
			nacc += 8;
		}
		int m = acc & MASK;

		acc >>= NICAM_BITS;
		nacc -= NICAM_BITS;
		if (m & (1 << (NICAM_BITS - 1))) {
			m -= 1 << NICAM_BITS; /* sign extend */
		}
		int s = shift[(i / 2 / NICAM_BLOCK) * 2 + (i & 1)];

		out[i] = (int16_t)(m * (1 << s));
	}
}
