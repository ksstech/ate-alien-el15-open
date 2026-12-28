// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_adc_drv.c — Auto-detecting 24-bit SPI4 ADC driver (HW 1.x SC1641 / HW 2.x LTD2220)
#include "el15_adc_drv.h"

#include <stddef.h>

// LTD2220 (ADS1220-compatible) SPI commands (verified v2_seg1 @ 0x08001406, 0x080014EC)
#define LTD_CMD_RESET   0x06U
#define LTD_CMD_START   0x08U
#define LTD_CMD_RDATA   0x10U
#define LTD_CMD_RREG(r, n)  ((uint8_t)(0x20U | (((r) & 3U) << 2) | (((n) - 1U) & 3U)))
#define LTD_CMD_WREG(r, n)  ((uint8_t)(0x40U | (((r) & 3U) << 2) | (((n) - 1U) & 3U)))

// SC1641 (AD7793-compatible) SPI commands (verified v1_seg1 @ 0x08001432, 0x0800144C)
#define SC_CMD_WRITE_MODE 0x08U
#define SC_CMD_WRITE_CFG  0x10U
#define SC_CMD_READ_STAT  0x40U
#define SC_CMD_READ_ID    0x60U
#define SC_CMD_READ_DATA  0x58U

static uint8_t u8Sc1641FsForRate(uint16_t u16Rate_sps)
{
    // AD7793/SC1641 FS[3:0] update rate encoding (internal 64 kHz clock)
    if (u16Rate_sps >= 350U) return 0x01U; // 470 Hz
    if (u16Rate_sps >= 180U) return 0x02U; // 242 Hz
    if (u16Rate_sps >= 90U)  return 0x03U; // 123 Hz
    if (u16Rate_sps >= 55U)  return 0x04U; // 62 Hz
    return 0x05U;                          // 50 Hz
}

static uint8_t u8LtdReg1ForRate(uint16_t u16Rate_sps)
{
    // ADS1220 Turbo mode (MODE=10 => bits[4:3]=10, CM=1 => bit2=1 => base 0x14)
    uint8_t u8Dr = 0U; // 40 SPS
    if (u16Rate_sps >= 2000U)     u8Dr = 6U; // 2000 SPS
    else if (u16Rate_sps >= 1200U) u8Dr = 5U; // 1200 SPS
    else if (u16Rate_sps >= 660U)  u8Dr = 4U; // 660 SPS
    else if (u16Rate_sps >= 350U)  u8Dr = 3U; // 350 SPS
    else if (u16Rate_sps >= 180U)  u8Dr = 2U; // 180 SPS
    else if (u16Rate_sps >= 90U)   u8Dr = 1U; // 90 SPS
    return (uint8_t)((u8Dr << 5) | 0x14U);
}

static void vLtdWriteRegs(el15_adc_drv_t *psDrv, uint8_t u8Start, const uint8_t *pu8Buf, uint8_t u8Len)
{
    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(LTD_CMD_WREG(u8Start, u8Len), psDrv->pvUd);
    for (uint8_t i = 0U; i < u8Len; i++) {
        psDrv->pfSpiXfer(pu8Buf[i], psDrv->pvUd);
    }
    psDrv->pfCsSet(true, psDrv->pvUd);
}

static void vLtdReadRegs(el15_adc_drv_t *psDrv, uint8_t u8Start, uint8_t *pu8Buf, uint8_t u8Len)
{
    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(LTD_CMD_RREG(u8Start, u8Len), psDrv->pvUd);
    for (uint8_t i = 0U; i < u8Len; i++) {
        pu8Buf[i] = psDrv->pfSpiXfer(0x00U, psDrv->pvUd);
    }
    psDrv->pfCsSet(true, psDrv->pvUd);
}

el15_adc_type_e eEl15AdcDetectAndInit(el15_adc_drv_t *psDrv, uint16_t u16Rate_sps)
{
    if (!psDrv || !psDrv->pfCsSet || !psDrv->pfSpiXfer) {
        return el15ADC_NONE;
    }
    psDrv->eType       = el15ADC_NONE;
    psDrv->u16Rate_sps = u16Rate_sps;

    // 1. Probe HW 2.x LTD2220 (ADS1220-compat, SPI Mode 1): write 4 config regs & verify readback (v2_seg1:0x08001476)
    if (psDrv->pfSetSpiMode) psDrv->pfSetSpiMode(1U, psDrv->pvUd);
    uint8_t au8Cfg[4] = { 0x91U, u8LtdReg1ForRate(u16Rate_sps), 0x00U, 0x02U };
    uint8_t au8Rd[4]  = { 0, 0, 0, 0 };
    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(LTD_CMD_RESET, psDrv->pvUd);
    psDrv->pfCsSet(true, psDrv->pvUd);
    if (psDrv->pfDelay_ms) psDrv->pfDelay_ms(2U, psDrv->pvUd);

    vLtdWriteRegs(psDrv, 0U, au8Cfg, 4U);
    vLtdReadRegs(psDrv, 0U, au8Rd, 4U);
    if (au8Rd[0] == au8Cfg[0] && au8Rd[1] == au8Cfg[1] &&
        au8Rd[2] == au8Cfg[2] && au8Rd[3] == au8Cfg[3]) {
        psDrv->pfCsSet(false, psDrv->pvUd);
        psDrv->pfSpiXfer(LTD_CMD_START, psDrv->pvUd);
        psDrv->pfCsSet(true, psDrv->pvUd);
        psDrv->eType = el15ADC_LTD2220;
        return el15ADC_LTD2220;
    }

    // 2. Probe HW 1.x SC1641 (AD7793-compat, SPI Mode 3): 32 clocks HIGH reset + ID read (v1_seg1:0x08001440)
    if (psDrv->pfSetSpiMode) psDrv->pfSetSpiMode(3U, psDrv->pvUd);
    psDrv->pfCsSet(false, psDrv->pvUd);
    for (int i = 0; i < 4; i++) {
        psDrv->pfSpiXfer(0xFFU, psDrv->pvUd);
    }
    psDrv->pfCsSet(true, psDrv->pvUd);
    if (psDrv->pfDelay_ms) psDrv->pfDelay_ms(2U, psDrv->pvUd);

    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(SC_CMD_READ_ID, psDrv->pvUd);
    uint8_t u8Id = psDrv->pfSpiXfer(0x00U, psDrv->pvUd);
    psDrv->pfCsSet(true, psDrv->pvUd);

    // AD7793/SC1641 low nibble ID is 0xB (or 0xA for AD7792-class)
    if ((u8Id & 0x0FU) == 0x0BU || (u8Id & 0x0FU) == 0x0AU) {
        // Program MODE register (continuous conversion + filter rate) and initial CONFIG (ch 0)
        psDrv->pfCsSet(false, psDrv->pvUd);
        psDrv->pfSpiXfer(SC_CMD_WRITE_MODE, psDrv->pvUd);
        psDrv->pfSpiXfer(0x00U, psDrv->pvUd);
        psDrv->pfSpiXfer(u8Sc1641FsForRate(u16Rate_sps), psDrv->pvUd);
        psDrv->pfCsSet(true, psDrv->pvUd);

        psDrv->eType = el15ADC_SC1641;
        (void)xEl15AdcSetMux(psDrv, 0U);
        return el15ADC_SC1641;
    }

    return el15ADC_NONE;
}

int xEl15AdcSetMux(el15_adc_drv_t *psDrv, uint8_t u8Ch)
{
    if (!psDrv || psDrv->eType == el15ADC_NONE || u8Ch > 2U) {
        return -1;
    }
    if (psDrv->eType == el15ADC_LTD2220) {
        // Verified v2_seg1 @ 0x08001396..0x080013D4: 0x90=AIN1, 0xA0=AIN2, 0xB0=AIN3
        static const uint8_t au8Mux[3] = { 0x91U, 0xA1U, 0xB1U };
        vLtdWriteRegs(psDrv, 0U, &au8Mux[u8Ch], 1U);
        return 0;
    }
    // SC1641 (AD7793) config register channel select (bits[2:0])
    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(0x10U, psDrv->pvUd); // Write CONFIG reg
    psDrv->pfSpiXfer(0x00U, psDrv->pvUd);
    psDrv->pfSpiXfer((uint8_t)(0x10U | (u8Ch & 0x07U)), psDrv->pvUd);
    psDrv->pfCsSet(true, psDrv->pvUd);
    return 0;
}

int32_t i32El15AdcRead24(el15_adc_drv_t *psDrv)
{
    if (!psDrv || psDrv->eType == el15ADC_NONE) {
        return 0;
    }
    uint8_t u8Cmd = (psDrv->eType == el15ADC_LTD2220) ? LTD_CMD_RDATA : SC_CMD_READ_DATA;
    psDrv->pfCsSet(false, psDrv->pvUd);
    psDrv->pfSpiXfer(u8Cmd, psDrv->pvUd);
    uint32_t u32Raw = ((uint32_t)psDrv->pfSpiXfer(0x00U, psDrv->pvUd) << 16);
    u32Raw |= ((uint32_t)psDrv->pfSpiXfer(0x00U, psDrv->pvUd) << 8);
    u32Raw |= (uint32_t)psDrv->pfSpiXfer(0x00U, psDrv->pvUd);
    psDrv->pfCsSet(true, psDrv->pvUd);

    if (psDrv->eType == el15ADC_LTD2220) {
        // Signed 24-bit two's complement (sbfx r4, r0, #0, #24 in v2_seg1:0x08001426)
        if (u32Raw & 0x800000UL) {
            u32Raw |= 0xFF000000UL;
        }
        return (int32_t)u32Raw;
    }
    // SC1641 offset-binary -> signed centered around 0x800000
    return (int32_t)u32Raw - 0x800000L;
}
