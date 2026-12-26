// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_clk.h — AT32F403AVGT7 verified 240/120/30 MHz clock configuration
#ifndef EL15_BSP_CLK_H
#define EL15_BSP_CLK_H

#include <stdint.h>

#define el15CLK_HEXT_HZ     8000000UL
#define el15CLK_HCLK_HZ     240000000UL
#define el15CLK_PCLK2_HZ    120000000UL
#define el15CLK_PCLK1_HZ    30000000UL

void vEl15BspClockInit240MHz(void);

#endif // EL15_BSP_CLK_H
