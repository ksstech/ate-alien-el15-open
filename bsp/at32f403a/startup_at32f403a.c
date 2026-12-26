// SPDX-License-Identifier: AGPL-3.0-or-later
// startup_at32f403a.c — Minimal bare-metal Cortex-M4F startup (zero heap)
#include "at32_regs.h"

#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void) { while (1) { __asm__ volatile("wfi"); } }

void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));

static void system_init(void)
{
    // Enable FPU CP10/CP11 full access (matches stock v2_seg1.bin SystemInit)
    SCB_CPACR |= (0xFUL << 20);
    // Relocate vector table to app slot base (0x08001000)
    SCB_VTOR = 0x08001000UL;
    __asm__ volatile("dsb" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
}

void Reset_Handler(void)
{
    // Copy .data from Flash to SRAM
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }
    // Zero .bss
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0U;
    }

    system_init();
    (void)main();
    while (1) {
        __asm__ volatile("wfi");
    }
}

// 97-entry vector table (16 core + 81 AT32F403A IRQs = 0x184 bytes)
__attribute__((section(".isr_vector"), used))
const uint32_t g_isr_vector[97] = {
    (uint32_t)(uintptr_t)&_estack,
    (uint32_t)(uintptr_t)Reset_Handler,
    (uint32_t)(uintptr_t)NMI_Handler,
    (uint32_t)(uintptr_t)HardFault_Handler,
    (uint32_t)(uintptr_t)MemManage_Handler,
    (uint32_t)(uintptr_t)BusFault_Handler,
    (uint32_t)(uintptr_t)UsageFault_Handler,
    0, 0, 0, 0,
    (uint32_t)(uintptr_t)SVC_Handler,
    (uint32_t)(uintptr_t)DebugMon_Handler,
    0,
    (uint32_t)(uintptr_t)PendSV_Handler,
    (uint32_t)(uintptr_t)SysTick_Handler,
    // IRQs 0..80 default to Default_Handler (overridden by BSP/app as needed)
    [16 ... 96] = (uint32_t)(uintptr_t)Default_Handler,
};
