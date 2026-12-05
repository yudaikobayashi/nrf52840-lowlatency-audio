/* Any fatal error drops into the UF2 bootloader, so a crash never needs buttons. */
#include <zephyr/kernel.h>
#include <zephyr/fatal.h>
#include <nrf.h>

void k_sys_fatal_error_handler(unsigned int reason, const z_arch_esf_t *esf)
{
	ARG_UNUSED(reason);
	ARG_UNUSED(esf);
	NRF_POWER->GPREGRET = 0x57;
	NVIC_SystemReset();
	CODE_UNREACHABLE;
}
