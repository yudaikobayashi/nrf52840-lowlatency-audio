/* Over-the-air format shared by TX and RX. */
#pragma once
#include <stdint.h>
#include <esb.h>

#define LINK_FRAMES      48 /* stereo frames per packet = 1 ms */
#define LINK_CHANNELS    2
#define LINK_RF_CHANNEL  40 /* 2440 MHz */

#include "nicam.h"

struct link_hdr {
	uint16_t seq;
} __packed;

/* header + NICAM-coded stereo block */
#define LINK_PAYLOAD (sizeof(struct link_hdr) + NICAM_BYTES(LINK_FRAMES))

static const uint8_t link_base_addr_0[4] = {0x5A, 0x3C, 0x96, 0xD2};
static const uint8_t link_base_addr_1[4] = {0xC2, 0xC2, 0xC2, 0xC2};
static const uint8_t link_prefix[1] = {0x71};

static inline int link_esb_common(void)
{
	int err = esb_set_base_address_0(link_base_addr_0);

	if (!err) {
		err = esb_set_base_address_1(link_base_addr_1);
	}
	if (!err) {
		err = esb_set_prefixes(link_prefix, 1);
	}
	if (!err) {
		err = esb_set_rf_channel(LINK_RF_CHANNEL);
	}
	return err;
}
