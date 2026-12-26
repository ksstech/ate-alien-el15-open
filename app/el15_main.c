// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_main.c — Complete AT32F403AVGT7 bare-metal firmware (zero heap, 124 KiB ZW Flash)
#include "at32_regs.h"
#include "el15_adc_drv.h"
#include "el15_atk_proto.h"
#include "el15_bsp_clk.h"
#include "el15_bsp_io.h"
#include "el15_config.h"
#include "el15_ctrl.h"
#include "el15_disp_pwr.h"
#include "el15_flash_nzw.h"
#include "el15_gfx_strip.h"
#include "el15_hist.h"
#include "el15_lcd_xmc.h"
#include "el15_ota.h"
#include "el15_profile.h"
#include "el15_rx_ring.h"
#include "el15_scpi.h"
#include "el15_storage.h"
#include "el15_ui.h"
#include "el15_usbd_cdc.h"

#include <string.h>

static volatile uint32_t g_u32Ms = 0U;
static el15_ctrl_t       g_sCtrl;
static el15_prof_store_t g_sProf;
static el15_disp_pwr_t   g_sDisp;
static el15_hist_t       g_sHist;       // 60 KiB live 2-tier 5/15/30/60/300 s ring
static el15_hist_t       g_sHistFreeze; // 60 KiB frozen snapshot for GRAPHS Pause/Inspect
static el15_plot_ctrl_t  g_sPlot;
static el15_adc_drv_t    g_sAdc;
static el15_storage_t    g_sStorage;
static el15_ota_t        g_sOta;
static el15_atk_proto_t  g_sAtk;
static el15_ui_state_t   g_sUi = { el15SCR_MAIN, 0U, &g_sPlot };
static uint16_t          g_au16Strip[el15LCD_W * el15STRIP_H]; // 10 KiB Option A strip buffer

static uint8_t           g_au8UsbRx[1024];
static uint8_t           g_au8BtRx[1024];
static el15_rx_ring_t    g_sUsbRing;
static el15_rx_ring_t    g_sBtRing;
static scpi_asm_t        g_sUsbAsm;
static scpi_asm_t        g_sBtAsm;

void SysTick_Handler(void) { g_u32Ms++; }

static void vHwGateOff(void)
{
    vEl15BspGateForceOff();
    g_sCtrl.load_on = false;
}

static void vHwWdtInit(void)
{
    WDT_CMD = WDT_CMD_ENABLE;
    WDT_CMD = WDT_CMD_UNLOCK;
    WDT_DIV = 4U;
    WDT_RLD = 625U;
    WDT_CMD = WDT_CMD_RELOAD;
}

static int xBtWrite(const void *p, int n, void *ud)
{
    (void)ud;
    if (!p || n <= 0) return 0;
    vEl15BspBtWrite((const uint8_t *)p, (uint32_t)n);
    return n;
}

static int xUsbWrite(const void *p, int n, void *ud)
{
    (void)ud;
    if (!p || n <= 0) return 0;
    const uint8_t *pu8 = (const uint8_t *)p;
    int iSent = 0;
    while (iSent < n) {
        uint32_t u32W = u32El15UsbdCdcWrite(pu8 + iSent, (uint32_t)(n - iSent));
        if (u32W == 0U) {
            vEl15UsbdCdcPoll();
            if (!bEl15UsbdCdcReady()) break;
        }
        iSent += (int)u32W;
    }
    return iSent;
}

static int xNzwRd(uint32_t b, uint32_t o, void *p, uint32_t l, void *c) { (void)c; return xEl15FlashNzwRead(b, o, p, l); }
static int xNzwWr(uint32_t b, uint32_t o, const void *p, uint32_t l, void *c) { (void)c; return xEl15FlashNzwProg(b, o, p, l); }
static int xNzwEr(uint32_t b, void *c) { (void)c; return xEl15FlashNzwErase(b); }

static void vFlushLcdStrip(int16_t i16Y, int16_t i16H, const uint16_t *pu16Px, void *pvUd)
{
    (void)pvUd;
    vEl15LcdXmcSetWin(0U, (uint16_t)i16Y, (uint16_t)(el15LCD_W - 1U), (uint16_t)(i16Y + i16H - 1));
    vEl15LcdXmcBlitRgb565(pu16Px, (uint32_t)el15LCD_W * (uint32_t)i16H);
}

static void vPollChannel(el15_rx_ring_t *psRing, scpi_asm_t *psAsm, scpi_t *psCtx,
                         el15_atk_proto_t *psAtk, uint32_t u32Now_ms)
{
    uint8_t u8Byte = 0U;
    for (;;) {
        el15_rx_pop_t eEv = el15_rx_ring_pop(psRing, &u8Byte);
        if (eEv == EL15_RX_POP_EMPTY) break;
        if (eEv == EL15_RX_POP_RESET) { vScpiAsmInit(psAsm); continue; }
        if (eEv == EL15_RX_POP_OVERFLOW) {
            vScpiAsmInit(psAsm);
            vScpiError(psCtx, -363, NULL);
            continue;
        }
        // Compile-gated atk-xtool binary demux (0xAF frames) on BT channel; ASCII passes to SCPI
        if (psAtk && bEl15AtkFeedByte(psAtk, u8Byte, u32Now_ms)) {
            continue;
        }
        int iRv = xScpiAsmFeed(psAsm, u8Byte);
        if (iRv == scpiASM_LINE) vScpiExec(psCtx, psAsm->acBuf);
        else if (iRv == scpiASM_REJECT) vScpiError(psCtx, psAsm->Err, NULL);
    }
}

int main(void)
{
    // P1: Force gate OFF before clocks or peripherals initialize
    vHwGateOff();
    vEl15BspClockInit240MHz();
    vEl15BspIoInit();
    vEl15LcdXmcInit();
    vEl15BspBtInit();
    vEl15BspSpi4Bind(&g_sAdc);
    (void)eEl15AdcDetectAndInit(&g_sAdc, 660U);
    vEl15UsbdCdcInit();

    el15_ctrl_init(&g_sCtrl, vHwGateOff);
    vEl15ProfInit(&g_sProf);
    el15_blkdev_t sNzwDev = { xNzwRd, xNzwWr, xNzwEr, NULL, el15FLASH_SECTOR_SZ, el15FLASH_LFS_SECTORS };
    if (xEl15StorageMount(&g_sStorage, &sNzwDev, true) == 0) {
        (void)xEl15StorageLoadProfiles(&g_sStorage, &g_sProf);
    }
    vEl15OtaInit(&g_sOta, &g_sStorage);
    vEl15DispPwrInit(&g_sDisp, 0U);
    vEl15HistInit(&g_sHist);
    vEl15PlotInit(&g_sPlot, &g_sHistFreeze, el15PLOT_DEFAULT_COLS);
    vEl15AtkInit(&g_sAtk, &g_sCtrl, xBtWrite, NULL, (g_sAdc.eType == el15ADC_SC1641) ? 10U : 20U);
    el15_scpi_init(&g_sCtrl, "ALIENTEK,EL15-OPEN,HW0001,0.1.0");
    vEl15ScpiBindEnv(&g_sProf, &g_sDisp, &g_sHist);
    vEl15ScpiBindStorage(&g_sStorage, &g_sOta);

    // Strip rasterizer initial boot-standby frame
    vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp, g_au16Strip, vFlushLcdStrip, NULL);

    el15_rx_ring_init(&g_sUsbRing, g_au8UsbRx, sizeof(g_au8UsbRx));
    el15_rx_ring_init(&g_sBtRing,  g_au8BtRx,  sizeof(g_au8BtRx));
    vScpiAsmInit(&g_sUsbAsm);
    vScpiAsmInit(&g_sBtAsm);

    scpi_t sUsbCtx; memset(&sUsbCtx, 0, sizeof(sUsbCtx));
    sUsbCtx.pfWrite = xUsbWrite; sUsbCtx.Chan = 0;

    scpi_t sBtCtx; memset(&sBtCtx, 0, sizeof(sBtCtx));
    sBtCtx.pfWrite = xBtWrite; sBtCtx.Chan = 1;

    // 1 kHz SysTick at HCLK = 240 MHz
    SYST_RVR = (el15CLK_HCLK_HZ / 1000UL) - 1UL;
    SYST_CVR = 0U;
    SYST_CSR = 7U;

    vHwWdtInit();

    uint32_t u32LastCtrl_ms = 0U;
    uint32_t u32LastUi_ms   = 0U;
    for (;;) {
        uint32_t u32Now_ms = g_u32Ms;
        vEl15UsbdCdcPoll();
        uint8_t au8UsbTmp[64];
        uint32_t u32Got = u32El15UsbdCdcRead(au8UsbTmp, sizeof(au8UsbTmp));
        if (u32Got > 0U) {
            el15_rx_ring_push(&g_sUsbRing, au8UsbTmp, u32Got);
        }
        uint8_t au8BtTmp[64];
        uint32_t u32BtGot = u32El15BspBtPollRead(au8BtTmp, sizeof(au8BtTmp));
        if (u32BtGot > 0U) {
            el15_rx_ring_push(&g_sBtRing, au8BtTmp, u32BtGot);
        }
        vPollChannel(&g_sUsbRing, &g_sUsbAsm, &sUsbCtx, NULL,    u32Now_ms);
        vPollChannel(&g_sBtRing,  &g_sBtAsm,  &sBtCtx,  &g_sAtk, u32Now_ms);

        if ((u32Now_ms - u32LastCtrl_ms) >= 5U) { // 200 Hz control & history tick
            u32LastCtrl_ms = u32Now_ms;
            if (u16El15BspKeysSample() != 0U) {
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_KEY, u32Now_ms);
            }
            vEl15BspSetRemoteSense(g_sCtrl.remote_sense);
            el15_safety_hb_ctrl(&g_sCtrl.safety, u32Now_ms);
            el15_safety_hb_samp(&g_sCtrl.safety, u32Now_ms);
            vEl15DispPwrTick(&g_sDisp, u32Now_ms);
            if (el15_safety_is_tripped(&g_sCtrl.safety)) {
                (void)bEl15DispPwrWake(&g_sDisp, el15WAKE_ALARM, u32Now_ms);
            }
            vEl15BspBacklightDuty_pct(u8El15DispPwrDuty_pct(&g_sDisp));
        }

        if ((u32Now_ms - u32LastUi_ms) >= 100U) { // 10 Hz strip UI refresh when awake
            u32LastUi_ms = u32Now_ms;
            if (g_sDisp.eState != el15DISP_SLEEP) {
                vEl15UiRenderFrame(&g_sUi, &g_sCtrl, &g_sProf, &g_sHist, &g_sDisp,
                                   g_au16Strip, vFlushLcdStrip, NULL);
            }
        }

        if (el15_safety_can_kick_wdt(&g_sCtrl.safety, u32Now_ms)) {
            WDT_CMD = WDT_CMD_RELOAD;
        }

        if (g_sCtrl.dfu_requested) {
            vHwGateOff();
            SCB_AIRCR = 0x05FA0004UL;
            while (1) {}
        }
    }
}
