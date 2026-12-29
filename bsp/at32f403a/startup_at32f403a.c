// SPDX-License-Identifier: AGPL-3.0-or-later
// startup_at32f403a.c — Minimal bare-metal Cortex-M4F startup (zero heap)
#include "at32_regs.h"

#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _siramfunc;
extern uint32_t _sramfunc;
extern uint32_t _eramfunc;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

void Reset_Handler(void);

// P1 Safety (A-03): Stackless, register-only fault handler — forces gate/DAC hard-OFF
// immediately even on stack-overflow HardFault (never touches SRAM or MSP).
__attribute__((naked)) void Default_Handler(void)
{
    __asm__ volatile(
        "cpsid i\n"
        // Enable GPIOA (APB2 bit 2) and TMR2+DAC (APB1 bits 0, 29) clocks
        "ldr r0, =0x40021018\n"    // CRM_APB2EN
        "ldr r1, [r0]\n"
        "orr r1, r1, #(1 << 2)\n"
        "str r1, [r0]\n"
        "ldr r0, =0x4002101C\n"    // CRM_APB1EN
        "ldr r1, [r0]\n"
        "orr r1, r1, #1\n"
        "orr r1, r1, #(1 << 29)\n"
        "str r1, [r0]\n"
        // Force PA1=0, PA2=0 (GPIOA_CLR)
        "ldr r0, =0x40010814\n"
        "movs r1, #6\n"
        "str r1, [r0]\n"
        // Force DAC1=0, DAC2=4095 inverting vernier HARD-OFF (DAC_D12RD)
        "ldr r0, =0x40007420\n"
        "ldr r1, =0x0FFF0000\n"
        "str r1, [r0]\n"
        // Force PB3 TMR2_CH2 aux PWM = 0 (TMR2_C2DT)
        "ldr r0, =0x40000038\n"
        "movs r1, #0\n"
        "str r1, [r0]\n"
        "dsb\n"
        "1: wfi\n"
        "b 1b\n"
        ".ltorg\n"
    );
}

void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));
void USART1_IRQHandler(void)  __attribute__((weak, alias("Default_Handler")));
void TMR5_IRQHandler(void)    __attribute__((weak, alias("Default_Handler")));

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
    // Copy .ramfunc from Flash to SRAM (B-09)
    uint32_t *src = &_siramfunc;
    uint32_t *dst = &_sramfunc;
    while (dst < &_eramfunc) {
        *dst++ = *src++;
    }
    // Copy .data from Flash to SRAM
    src = &_sidata;
    dst = &_sdata;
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
    // IRQs 0..36 default to Default_Handler; IRQ 37 (index 53) = USART1 (A-08); IRQ 50 (index 66) = TMR5 (C-07)
    [16 ... 52] = (uint32_t)(uintptr_t)Default_Handler,
    [53]        = (uint32_t)(uintptr_t)USART1_IRQHandler,
    [54 ... 65] = (uint32_t)(uintptr_t)Default_Handler,
    [66]        = (uint32_t)(uintptr_t)TMR5_IRQHandler,
    [67 ... 96] = (uint32_t)(uintptr_t)Default_Handler,
};
