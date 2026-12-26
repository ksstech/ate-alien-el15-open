// SPDX-License-Identifier: AGPL-3.0-or-later
// at32_regs.h — Minimal verified register definitions for AT32F403A
// Addresses cross-checked against v2_seg1.bin literal pools (docs/HARDWARE_MAP.md)
#ifndef EL15_AT32_REGS_H
#define EL15_AT32_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define REG16(addr) (*(volatile uint16_t *)(uintptr_t)(addr))

// Cortex-M4 Core Peripherals
#define SCB_VTOR          REG32(0xE000ED08UL)
#define SCB_AIRCR         REG32(0xE000ED0CUL)
#define SCB_CPACR         REG32(0xE000ED88UL)

#define SYST_CSR          REG32(0xE000E010UL)
#define SYST_RVR          REG32(0xE000E014UL)
#define SYST_CVR          REG32(0xE000E018UL)

// AT32F403A Bus Peripherals
#define CRM_BASE          0x40021000UL
#define CRM_CTRL          REG32(CRM_BASE + 0x00UL)
#define CRM_CFG           REG32(CRM_BASE + 0x04UL)
#define CRM_APB2EN        REG32(CRM_BASE + 0x18UL)
#define CRM_APB1EN        REG32(CRM_BASE + 0x1CUL)

#define WDT_BASE          0x40003000UL
#define WDT_CMD           REG32(WDT_BASE + 0x00UL)
#define WDT_DIV           REG32(WDT_BASE + 0x04UL)
#define WDT_RLD           REG32(WDT_BASE + 0x08UL)
#define WDT_STS           REG32(WDT_BASE + 0x0CUL)

#define WDT_CMD_ENABLE    0x0000CCCCUL
#define WDT_CMD_UNLOCK    0x00005555UL
#define WDT_CMD_RELOAD    0x0000AAAAUL

#define GPIOA_BASE        0x40010800UL
#define GPIOB_BASE        0x40010C00UL
#define GPIOC_BASE        0x40011000UL
#define GPIOD_BASE        0x40011400UL
#define GPIOE_BASE        0x40011800UL

#define USART1_BASE       0x40013800UL
#define USART1_STS        REG32(USART1_BASE + 0x00UL)
#define USART1_DT         REG32(USART1_BASE + 0x04UL)
#define USART1_BAUDR      REG32(USART1_BASE + 0x08UL)
#define USART1_CTRL1      REG32(USART1_BASE + 0x0CUL)

#define USBD_BASE         0x40005C00UL
#define DAC_BASE          0x40007400UL
#define ADC2_BASE         0x40012800UL

// System memory info (AT32F403A)
#define AT32_FLASH_SIZE_KB  REG16(0x1FFFF7E0UL)
#define AT32_UID_ADDR       0x1FFFF7E8UL
#define AT32_OPT_ADDR       0x1FFFF800UL

#endif // EL15_AT32_REGS_H
