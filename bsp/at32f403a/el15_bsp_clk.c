// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_clk.c — Verified AT32F403AVGT7 240 MHz PLL init (matches v2_seg2:0x080398FC)
#include "el15_bsp_clk.h"
#include "at32_regs.h"

#define CRM_MISC3           REG32(CRM_BASE + 0x54UL)

void vEl15BspClockInit240MHz(void)
{
    // Enable HEXT (8 MHz external crystal) and wait for stable flag
    CRM_CTRL |= (1UL << 16);
    while ((CRM_CTRL & (1UL << 17)) == 0UL) {}

    // Configure PLL: src=HEXT (bit16=1, bit17=0), mult=30 (raw=29 => low4=0xD @18, high2=0x1 @29), GT72M (bit31=1)
    uint32_t u32Cfg = CRM_CFG;
    u32Cfg &= ~((1UL << 16) | (1UL << 17) | (0xFUL << 18) | (0x3UL << 29) | (1UL << 31));
    u32Cfg |= (1UL << 16) | (0xDUL << 18) | (0x1UL << 29) | (1UL << 31);
    // Prescalers verified from v2_seg2:0x08039954..0x08039964: HCLK=/1 (0), PCLK2=/2 (4), PCLK1=/8 (6)
    u32Cfg &= ~((0xFUL << 4) | (0x7UL << 8) | (0x7UL << 11));
    u32Cfg |= (6UL << 8) | (4UL << 11);
    CRM_CFG = u32Cfg;

    // Enable PLL and wait for lock
    CRM_CTRL |= (1UL << 24);
    while ((CRM_CTRL & (1UL << 25)) == 0UL) {}

    // Enable auto-step mode (bit4 of CRM_MISC3) for smooth transition >108 MHz, switch SCLK to PLL (2)
    CRM_MISC3 |= (1UL << 4);
    CRM_CFG = (CRM_CFG & ~3UL) | 2UL;
    while (((CRM_CFG >> 2) & 3UL) != 2UL) {}
    CRM_MISC3 &= ~(1UL << 4);
}
