/* NICAM-style near-instantaneous companding: per 32-sample block one 3-bit
 * shift, each sample sent as a 10-bit signed mantissa. 16 bit -> ~10.1 bit.
 */
#pragma once
#include <stdint.h>

#define NICAM_BLOCK   16
#define NICAM_BITS    10

/* frames: stereo frames, multiple of NICAM_BLOCK. Interleaved L/R in/out. */
#define NICAM_BYTES(frames) \
	(((frames) * 2 / NICAM_BLOCK + 1) / 2 + (frames) * 2 * NICAM_BITS / 8)

void nicam_encode(const int16_t *in, int frames, uint8_t *out);
void nicam_decode(const uint8_t *in, int frames, int16_t *out);
