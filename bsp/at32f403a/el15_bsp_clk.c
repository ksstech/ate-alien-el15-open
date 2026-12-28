// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_clk.c — Verified AT32F403AVGT7 240 MHz PLL init (matches v2_seg2:0x080398FC)
#include "el15_bsp_clk.h"
#include "at32_regs.h"

#define CRM_MISC3           REG32(CRM_BASE + 0x54UL)
#define CLK_WAIT_LIMIT      2000000UL

void vEl15BspClockInit240MHz(void)
{
    uint32_t u32Guard;

    // A-19: Ensure HICK is enabled and switch SCLK -> HICK before mutating PLL
    // (Stage-1 boot stub / DFU bootloader jumps into app with PLL already active!)
    CRM_CTRL |= (1UL << 0); // HICKEN
    u32Guard = CLK_WAIT_LIMIT;
    while (((CRM_CTRL & (1UL << 1)) == 0UL) && u32Guard--) {}

    if (((CRM_CFG >> 2) & 3UL) != 0UL) {
        CRM_MISC3 |= (1UL << 4); // Auto-step enable when stepping down from >108 MHz
        CRM_CFG &= ~3UL;         // SCLK = HICK (0)
        u32Guard = CLK_WAIT_LIMIT;
        while ((((CRM_CFG >> 2) & 3UL) != 0UL) && u32Guard--) {}
        CRM_MISC3 &= ~(1UL << 4);
    }

    // Disable PLL and wait until PLLSTBL clears before reconfiguring CRM_CFG
    if (CRM_CTRL & (1UL << 24)) {
        CRM_CTRL &= ~(1UL << 24);
        u32Guard = CLK_WAIT_LIMIT;
        while (((CRM_CTRL & (1UL << 25)) != 0UL) && u32Guard--) {}
    }

    // Enable HEXT (8 MHz external crystal) and wait for stable flag (bounded)
    CRM_CTRL |= (1UL << 16);
    u32Guard = CLK_WAIT_LIMIT;
    while (((CRM_CTRL & (1UL << 17)) == 0UL) && u32Guard--) {}
    if ((CRM_CTRL & (1UL << 17)) == 0UL) {
        return; // HEXT failed: remain safely on HICK instead of hanging forever
    }

    // Configure PLL: src=HEXT (bit16=1, bit17=0), mult=30 (raw=29 => low4=0xD @18, high2=0x1 @29), GT72M (bit31=1)
    uint32_t u32Cfg = CRM_CFG;
    u32Cfg &= ~((1UL << 16) | (1UL << 17) | (0xFUL << 18) | (0x3UL << 29) | (1UL << 31));
    u32Cfg |= (1UL << 16) | (0xDUL << 18) | (0x1UL << 29) | (1UL << 31);
    // Prescalers: HCLK=/1 (0), PCLK2=/2 (4 -> 120 MHz), PCLK1=/8 (6 -> 30 MHz)
    // A-11: ADCDIV=/6 (bits[15:14]=2, bit28=0 -> 120 MHz / 6 = 20 MHz <= 28 MHz max spec)
    u32Cfg &= ~((0xFUL << 4) | (0x7UL << 8) | (0x7UL << 11) | (0x3UL << 14) | (1UL << 28));
    u32Cfg |= (6UL << 8) | (4UL << 11) | (2UL << 14);
    CRM_CFG = u32Cfg;

    // Enable PLL and wait for lock (bounded)
    CRM_CTRL |= (1UL << 24);
    u32Guard = CLK_WAIT_LIMIT;
    while (((CRM_CTRL & (1UL << 25)) == 0UL) && u32Guard--) {}
    if ((CRM_CTRL & (1UL << 25)) == 0UL) {
        return;
    }

    // Enable auto-step mode (bit4 of CRM_MISC3) for smooth transition >108 MHz, switch SCLK to PLL (2)
    CRM_MISC3 |= (1UL << 4);
    CRM_CFG = (CRM_CFG & ~3UL) | 2UL;
    u32Guard = CLK_WAIT_LIMIT;
    while ((((CRM_CFG >> 2) & 3UL) != 2UL) && u32Guard--) {}
    CRM_MISC3 &= ~(1UL << 4);
}
