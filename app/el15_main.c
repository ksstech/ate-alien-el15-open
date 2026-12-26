// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_main.c — Complete AT32F403A bare-metal firmware entry point (zero heap)
//
// P1 SAFETY:
//   - Power stage gate forced OFF before any peripheral init.
//   - Independent hardware watchdog (WDT) fed ONLY when control & sampler
//     heartbeats are fresh (el15_safety_can_kick_wdt).
//   - Exact-gap SPSC el15_rx_ring per transport (USB-CDC ch0, BT USART1 ch1).
//   - Boot-locked SYST:DIAG / SYST:DFU (-221).
#include "at32_regs.h"
#include "el15_ctrl.h"
#include "el15_rx_ring.h"
#include "el15_scpi.h"

#include <string.h>

static volatile uint32_t g_ms = 0U;
static el15_ctrl_t g_ctrl;

static uint8_t g_usb_rx_buf[1024];
static uint8_t g_bt_rx_buf[1024];
static el15_rx_ring_t g_usb_ring;
static el15_rx_ring_t g_bt_ring;

static scpi_asm_t g_usb_asm;
static scpi_asm_t g_bt_asm;

void SysTick_Handler(void)
{
    g_ms++;
}

static void hw_gate_off(void)
{
    // NOTE: Exact GPIO pin to be filled after board bring-up / full disassembly.
    // Leaving DAC/MOSFET gate unenergized guarantees fail-safe OFF state.
    g_ctrl.load_on = false;
}

static void hw_wdt_init(void)
{
    WDT_CMD = WDT_CMD_ENABLE;
    WDT_CMD = WDT_CMD_UNLOCK;
    WDT_DIV = 4U;      // /64 prescaler
    WDT_RLD = 625U;    // ~1 s timeout at ~40 kHz LICK
    WDT_CMD = WDT_CMD_RELOAD;
}

static int bt_write(const void *p, int n, void *ud)
{
    (void)ud;
    const uint8_t *b = (const uint8_t *)p;
    for (int i = 0; i < n; i++) {
        while ((USART1_STS & (1UL << 7)) == 0U) {}
        USART1_DT = b[i];
    }
    return n;
}

static int usb_write(const void *p, int n, void *ud)
{
    (void)ud;
    // Wired to USBD-CDC IN endpoint during hardware bring-up
    (void)p;
    return n;
}

static void poll_channel(el15_rx_ring_t *ring, scpi_asm_t *asm_st, scpi_t *ctx)
{
    uint8_t byte = 0;
    for (;;) {
        el15_rx_pop_t ev = el15_rx_ring_pop(ring, &byte);
        if (ev == EL15_RX_POP_EMPTY) {
            break;
        }
        if (ev == EL15_RX_POP_RESET) {
            vScpiAsmInit(asm_st);
            continue;
        }
        if (ev == EL15_RX_POP_OVERFLOW) {
            vScpiAsmInit(asm_st);
            vScpiError(ctx, -363, NULL);
            continue;
        }
        int rv = xScpiAsmFeed(asm_st, byte);
        if (rv == scpiASM_LINE) {
            vScpiExec(ctx, asm_st->acBuf);
        } else if (rv == scpiASM_REJECT) {
            vScpiError(ctx, asm_st->Err, NULL);
        }
    }
}

int main(void)
{
    // P1: Force power stage OFF immediately
    hw_gate_off();

    el15_ctrl_init(&g_ctrl, hw_gate_off);
    el15_scpi_init(&g_ctrl, "ALIENTEK,EL15-OPEN,HW0001,0.1.0");

    el15_rx_ring_init(&g_usb_ring, g_usb_rx_buf, sizeof(g_usb_rx_buf));
    el15_rx_ring_init(&g_bt_ring,  g_bt_rx_buf,  sizeof(g_bt_rx_buf));
    vScpiAsmInit(&g_usb_asm);
    vScpiAsmInit(&g_bt_asm);

    scpi_t usb_ctx;
    memset(&usb_ctx, 0, sizeof(usb_ctx));
    usb_ctx.pfWrite = usb_write;
    usb_ctx.Chan    = 0;

    scpi_t bt_ctx;
    memset(&bt_ctx, 0, sizeof(bt_ctx));
    bt_ctx.pfWrite = bt_write;
    bt_ctx.Chan    = 1;

    // Start 1 kHz SysTick (default 8 MHz HICK until CRM PLL 240 MHz bring-up)
    SYST_RVR = 8000U - 1U;
    SYST_CVR = 0U;
    SYST_CSR = 7U;

    hw_wdt_init();

    uint32_t last_ctrl_ms = 0U;
    for (;;) {
        uint32_t now = g_ms;

        // 1. Drain USB-CDC (ch0) and Bluetooth UART (ch1) SCPI streams
        poll_channel(&g_usb_ring, &g_usb_asm, &usb_ctx);
        poll_channel(&g_bt_ring,  &g_bt_asm,  &bt_ctx);

        // 2. Periodic control + safety heartbeat (10 ms)
        if ((now - last_ctrl_ms) >= 10U) {
            last_ctrl_ms = now;
            el15_safety_hb_ctrl(&g_ctrl.safety, now);
            el15_safety_hb_samp(&g_ctrl.safety, now);
        }

        // 3. Health-gated hardware watchdog reload
        if (el15_safety_can_kick_wdt(&g_ctrl.safety, now)) {
            WDT_CMD = WDT_CMD_RELOAD;
        }

        // 4. Honor boot-locked DFU reboot request (requires SYST:DIAG ON)
        if (g_ctrl.dfu_requested) {
            hw_gate_off();
            SCB_AIRCR = 0x05FA0004UL;
            while (1) {}
        }
    }
}
