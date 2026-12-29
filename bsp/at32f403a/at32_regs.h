// SPDX-License-Identifier: AGPL-3.0-or-later
// at32_regs.h — Verified register definitions for AT32F403AVGT7
// Cross-checked against v2_seg1.bin/v2_seg2.bin and Artery at32f403a_407.h (BSD-3-Clause).
#ifndef EL15_AT32_REGS_H
#define EL15_AT32_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define REG16(addr) (*(volatile uint16_t *)(uintptr_t)(addr))

// Cortex-M4 Core Peripherals
#define SCB_VTOR            REG32(0xE000ED08UL)
#define SCB_AIRCR           REG32(0xE000ED0CUL)
#define SCB_CPACR           REG32(0xE000ED88UL)

#define SYST_CSR            REG32(0xE000E010UL)
#define SYST_RVR            REG32(0xE000E014UL)
#define SYST_CVR            REG32(0xE000E018UL)

// Cortex-M4 CoreDebug & DWT Cycle Counter (used only when EL15_ENABLE_PERF=1)
#define COREDEBUG_DEMCR        REG32(0xE000EDFCUL)
#define COREDEBUG_DEMCR_TRCENA (1UL << 24)
#define DWT_CTRL               REG32(0xE0001000UL)
#define DWT_CTRL_CYCCNTENA     (1UL << 0)
#define DWT_CTRL_NOCYCCNT      (1UL << 25)
#define DWT_CYCCNT             REG32(0xE0001004UL)

// CRM (Clock and Reset Management) — 0x40021000
#define CRM_BASE            0x40021000UL
#define CRM_CTRL            REG32(CRM_BASE + 0x00UL)
#define CRM_CFG             REG32(CRM_BASE + 0x04UL)
#define CRM_AHBEN           REG32(CRM_BASE + 0x14UL)
#define CRM_APB2EN          REG32(CRM_BASE + 0x18UL)
#define CRM_APB1EN          REG32(CRM_BASE + 0x1CUL)
#define CRM_MISC1           REG32(CRM_BASE + 0x30UL)
#define CRM_MISC2           REG32(CRM_BASE + 0x50UL)
#define CRM_MISC3           REG32(CRM_BASE + 0x54UL)

// ACC (Auto Clock Calibration for 48 MHz HICK via USB SOF) — 0x40015800
#define ACC_BASE            0x40015800UL
#define ACC_STS             REG32(ACC_BASE + 0x00UL)
#define ACC_CTRL1           REG32(ACC_BASE + 0x04UL)
#define ACC_CTRL2           REG32(ACC_BASE + 0x08UL)
#define ACC_C1              REG32(ACC_BASE + 0x0CUL)
#define ACC_C2              REG32(ACC_BASE + 0x10UL)
#define ACC_C3              REG32(ACC_BASE + 0x14UL)

// WDT (Independent Watchdog) — 0x40003000
#define WDT_BASE            0x40003000UL
#define WDT_CMD             REG32(WDT_BASE + 0x00UL)
#define WDT_DIV             REG32(WDT_BASE + 0x04UL)
#define WDT_RLD             REG32(WDT_BASE + 0x08UL)
#define WDT_STS             REG32(WDT_BASE + 0x0CUL)

#define WDT_CMD_ENABLE      0x0000CCCCUL
#define WDT_CMD_UNLOCK      0x00005555UL
#define WDT_CMD_RELOAD      0x0000AAAAUL

// IOMUX & EXINT — 0x40010000 / 0x40010400 (AT32F403A GMUX verified in v2_seg1.bin)
#define IOMUX_BASE          0x40010000UL
#define IOMUX_REMAP         REG32(IOMUX_BASE + 0x04UL)
#define IOMUX_EXINTC(n)     REG32(IOMUX_BASE + 0x08UL + ((uint32_t)(n) * 4UL))
#define IOMUX_REMAP2        REG32(IOMUX_BASE + 0x1CUL)
#define IOMUX_REMAP3        REG32(IOMUX_BASE + 0x20UL)
#define IOMUX_REMAP4        REG32(IOMUX_BASE + 0x24UL) // TMR3_GMUX[11:8], TMR2_GMUX[5:4]
#define IOMUX_REMAP5        REG32(IOMUX_BASE + 0x2CUL) // USART1_GMUX[19:16]
#define IOMUX_REMAP6        REG32(IOMUX_BASE + 0x30UL) // XMC_NADV_GMUX[27], SWJTAG_GMUX[18:16]

#define EXINT_BASE          0x40010400UL
#define EXINT_INTEN         REG32(EXINT_BASE + 0x00UL)
#define EXINT_POLCFG1       REG32(EXINT_BASE + 0x08UL)
#define EXINT_POLCFG2       REG32(EXINT_BASE + 0x0CUL)
#define EXINT_INTSTS        REG32(EXINT_BASE + 0x14UL)

// GPIO Ports — 0x40010800..0x40011800
#define GPIOA_BASE          0x40010800UL
#define GPIOB_BASE          0x40010C00UL
#define GPIOC_BASE          0x40011000UL
#define GPIOD_BASE          0x40011400UL
#define GPIOE_BASE          0x40011800UL

#define GPIO_CFGLR(base)    REG32((base) + 0x00UL)
#define GPIO_CFGHR(base)    REG32((base) + 0x04UL)
#define GPIO_IDT(base)      REG32((base) + 0x08UL)
#define GPIO_ODT(base)      REG32((base) + 0x0CUL)
#define GPIO_SCR(base)      REG32((base) + 0x10UL)
#define GPIO_CLR(base)      REG32((base) + 0x14UL)

// USART1 (remapped PB6/PB7 -> internal BT module @ 115200 bps) — 0x40013800
#define USART1_BASE         0x40013800UL
#define USART1_STS          REG32(USART1_BASE + 0x00UL)
#define USART1_DT           REG32(USART1_BASE + 0x04UL)
#define USART1_BAUDR        REG32(USART1_BASE + 0x08UL)
#define USART1_CTRL1        REG32(USART1_BASE + 0x0CUL)
#define USART1_CTRL2        REG32(USART1_BASE + 0x10UL)
#define USART1_CTRL3        REG32(USART1_BASE + 0x14UL)

// SPI4 (PE2/PE4/PE5/PE6 -> 24-bit ADC SC1641 or LTD2220) — 0x40004000
#define SPI4_BASE           0x40004000UL
#define SPI4_CTRL1          REG32(SPI4_BASE + 0x00UL)
#define SPI4_CTRL2          REG32(SPI4_BASE + 0x04UL)
#define SPI4_STS            REG32(SPI4_BASE + 0x08UL)
#define SPI4_DT             REG32(SPI4_BASE + 0x0CUL)

// USBD Full-Speed Device Controller + 512 B Packet Buffer — 0x40005C00 / 0x40006000
#define USBD_BASE           0x40005C00UL
#define USBD_PMA_BASE       0x40006000UL
#define USBD_EPT(n)         REG32(USBD_BASE + ((uint32_t)(n) * 4UL))
#define USBD_CTRL           REG32(USBD_BASE + 0x40UL)
#define USBD_INTSTS         REG32(USBD_BASE + 0x44UL)
#define USBD_SOFRNUM        REG32(USBD_BASE + 0x48UL)
#define USBD_DEVADDR        REG32(USBD_BASE + 0x4CUL)
#define USBD_BUFTBL         REG32(USBD_BASE + 0x50UL)
#define USBD_CFG            REG32(USBD_BASE + 0x60UL)

// DAC & ADC2 — 0x40007400 / 0x40012800
#define DAC_BASE            0x40007400UL
#define DAC_CTRL            REG32(DAC_BASE + 0x00UL)
#define DAC_D1DTH12R        REG32(DAC_BASE + 0x08UL)
#define DAC_D2DTH12R        REG32(DAC_BASE + 0x14UL)
#define DAC_D12RD           REG32(DAC_BASE + 0x20UL) // Dual 12-bit right-aligned: [11:0]=CH1, [27:16]=CH2

#define ADC2_BASE           0x40012800UL
#define ADC2_STS            REG32(ADC2_BASE + 0x00UL)
#define ADC2_CTRL1          REG32(ADC2_BASE + 0x04UL)
#define ADC2_CTRL2          REG32(ADC2_BASE + 0x08UL)
#define ADC2_SPT2           REG32(ADC2_BASE + 0x10UL)
#define ADC2_OSQ1           REG32(ADC2_BASE + 0x2CUL)
#define ADC2_OSQ3           REG32(ADC2_BASE + 0x34UL)
#define ADC2_ODT            REG32(ADC2_BASE + 0x4CUL)

// Timers — TMR1 (0x40012C00), TMR2 (0x40000000), TMR3 (0x40000400), TMR5 (0x40000C00)
#define TMR1_BASE           0x40012C00UL
#define TMR2_BASE           0x40000000UL
#define TMR3_BASE           0x40000400UL
#define TMR5_BASE           0x40000C00UL

// Flash Controller (Bank 1 + Bank 2 NZW) — 0x40022000
#define FLASH_REG_BASE      0x40022000UL
#define FLASH_PSR           REG32(FLASH_REG_BASE + 0x00UL)
#define FLASH_UNLOCK        REG32(FLASH_REG_BASE + 0x04UL)
#define FLASH_STS           REG32(FLASH_REG_BASE + 0x0CUL)
#define FLASH_CTRL          REG32(FLASH_REG_BASE + 0x10UL)
#define FLASH_ADDR          REG32(FLASH_REG_BASE + 0x14UL)
#define FLASH_UNLOCK2       REG32(FLASH_REG_BASE + 0x44UL)
#define FLASH_STS2          REG32(FLASH_REG_BASE + 0x4CUL)
#define FLASH_CTRL2         REG32(FLASH_REG_BASE + 0x50UL)
#define FLASH_ADDR2         REG32(FLASH_REG_BASE + 0x54UL)

// System memory info (AT32F403A)
#define AT32_FLASH_SIZE_KB  REG16(0x1FFFF7E0UL)
#define AT32_UID_ADDR       0x1FFFF7E8UL
#define AT32_OPT_ADDR       0x1FFFF800UL

#endif // EL15_AT32_REGS_H
