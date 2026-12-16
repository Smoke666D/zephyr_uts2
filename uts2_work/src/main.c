/*
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */


#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <soc.h>
#include <stm32_ll_pwr.h>
#include <stm32_ll_system.h>

int main(void)
{
	uint32_t vos_raw = LL_PWR_GetRegulVoltageScaling();
	int vos = (vos_raw == LL_PWR_REGU_VOLTAGE_SCALE0) ? 0 :
	          (vos_raw == LL_PWR_REGU_VOLTAGE_SCALE1) ? 1 :
	          (vos_raw == LL_PWR_REGU_VOLTAGE_SCALE2) ? 2 : 3;

	uint32_t lat = LL_FLASH_GetLatency();
	uint32_t wrhf = (FLASH->ACR & FLASH_ACR_WRHIGHFREQ_Msk) >> FLASH_ACR_WRHIGHFREQ_Pos;

	printk("CPU=%u Hz, VOS=%d (raw=0x%08lx), FLASH_ACR=0x%08lx (LAT=%lu WS, WRHF=%lu)\n",
	       sys_clock_hw_cycles_per_sec(), vos, (unsigned long)vos_raw,
	       (unsigned long)FLASH->ACR, (unsigned long)lat, (unsigned long)wrhf);

	return 0;
}
