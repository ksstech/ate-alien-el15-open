// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_lcd_xmc.c — Direct 8-bit 8080 Parallel XMC LCD driver (JD9853 + ST7789V auto-detect)
// Verified against v2_seg1.bin:0x08008F7C..0x08009758 and 0x08019608..0x080197BC.
#include "el15_lcd_xmc.h"
#include "at32_regs.h"

#include <stddef.h>

#define LCD_CMD_REG   (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_CMD_ADDR)
#define LCD_DATA_REG  (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_DATA_ADDR)

#define XMC_BK1CTRL1  REG32(0xA0000000UL)
#define XMC_BK1TMG1   REG32(0xA0000004UL)
#define XMC_BK1TMGWR1 REG32(0xA0000104UL)

static uint32_t s_u32LcdId = 0U;

static void vLcdDelay_ms(uint32_t u32Ms)
{
    for (uint32_t m = 0U; m < u32Ms; m++) {
        for (volatile uint32_t i = 0U; i < 48000UL; i++) {}
    }
}

static void vPinCfg(uint32_t u32Port, uint8_t u8Pin, uint32_t u32Mode)
{
    uint32_t u32Sh = (uint32_t)(u8Pin & 7U) * 4U;
    if (u8Pin < 8U) {
        GPIO_CFGLR(u32Port) = (GPIO_CFGLR(u32Port) & ~(0xFUL << u32Sh)) | ((u32Mode & 0xFUL) << u32Sh);
    } else {
        GPIO_CFGHR(u32Port) = (GPIO_CFGHR(u32Port) & ~(0xFUL << u32Sh)) | ((u32Mode & 0xFUL) << u32Sh);
    }
}

static void vCmdSeq(uint8_t u8Cmd, const uint8_t *pu8Dat, uint8_t u8Len)
{
    LCD_CMD_REG = u8Cmd;
    for (uint8_t i = 0U; i < u8Len; i++) {
        LCD_DATA_REG = pu8Dat[i];
    }
}

void vEl15LcdXmcCmd(uint8_t u8Cmd)  { LCD_CMD_REG  = u8Cmd; }
void vEl15LcdXmcData8(uint8_t u8Dat) { LCD_DATA_REG = u8Dat; }

uint32_t u32El15LcdXmcReadId(void)
{
    LCD_CMD_REG = 0x04U;
    uint32_t u32Id = ((uint32_t)LCD_DATA_REG << 24);
    u32Id |= ((uint32_t)LCD_DATA_REG << 16);
    u32Id |= ((uint32_t)LCD_DATA_REG << 8);
    u32Id |= (uint32_t)LCD_DATA_REG;
    return u32Id & 0x00FFFFFFUL;
}

uint32_t u32El15LcdXmcGetCachedId(void)
{
    return s_u32LcdId;
}

static void vInitJd9853(void)
{
    // Exact verified JD9853 sequence from v2_seg1.bin:0x080090B4..0x08009310
    static const uint8_t c_df[]  = { 0x98, 0x53 };
    static const uint8_t c_de0[] = { 0x00 };
    static const uint8_t c_b2[]  = { 0x30 };
    static const uint8_t c_b7a[] = { 0x00, 0x29, 0x00, 0x51 };
    static const uint8_t c_bba[] = { 0x3C, 0x2F, 0x66, 0x73, 0x63, 0xF0 };
    static const uint8_t c_bc[]  = { 0x77 };
    static const uint8_t c_c0[]  = { 0x24, 0xA4 };
    static const uint8_t c_c1a[] = { 0x12 };
    static const uint8_t c_c3[]  = { 0x7D, 0x07, 0x15, 0x07, 0xCB, 0x71, 0x72, 0x77 };
    static const uint8_t c_c4a[] = { 0x00, 0x00, 0xA0, 0x79, 0x0A, 0x09, 0x16, 0x79, 0x0B, 0x0B, 0x16, 0x82 };
    static const uint8_t c_c8[]  = {
        0x3F, 0x39, 0x33, 0x30, 0x36, 0x3B, 0x36, 0x36, 0x32, 0x2E, 0x27, 0x15, 0x0F, 0x06, 0x00, 0x01,
        0x3F, 0x39, 0x33, 0x30, 0x36, 0x3B, 0x36, 0x36, 0x32, 0x2E, 0x27, 0x15, 0x0F, 0x06, 0x00, 0x01
    };
    static const uint8_t c_d0[]  = { 0x04, 0x06, 0x6B, 0x0F, 0x00 };
    static const uint8_t c_d7a[] = { 0x00, 0x30 };
    static const uint8_t c_e6[]  = { 0x10 };
    static const uint8_t c_de1[] = { 0x01 };
    static const uint8_t c_bbb[] = { 0x04 };
    static const uint8_t c_d7b[] = { 0x12 };
    static const uint8_t c_b7b[] = { 0x03, 0x13, 0xEF, 0x39, 0x39 };
    static const uint8_t c_c1b[] = { 0x14, 0x15, 0xC0 };
    static const uint8_t c_c2[]  = { 0x06, 0x3A };
    static const uint8_t c_c4b[] = { 0x72, 0x12 };
    static const uint8_t c_be[]  = { 0x00 };
    static const uint8_t c_de2[] = { 0x02 };
    static const uint8_t c_e5a[] = { 0x00, 0x02 };
    static const uint8_t c_e5b[] = { 0x01, 0x02 };
    static const uint8_t c_35[]  = { 0x00 };
    static const uint8_t c_36[]  = { 0x60 }; // Landscape right-side-up on JD9853
    static const uint8_t c_3a[]  = { 0x05 }; // RGB565

    vCmdSeq(0xDFU, c_df,  sizeof(c_df));
    vCmdSeq(0xDEU, c_de0, sizeof(c_de0));
    vCmdSeq(0xB2U, c_b2,  sizeof(c_b2));
    vCmdSeq(0xB7U, c_b7a, sizeof(c_b7a));
    vCmdSeq(0xBBU, c_bba, sizeof(c_bba));
    vCmdSeq(0xBCU, c_bc,  sizeof(c_bc));
    vCmdSeq(0xC0U, c_c0,  sizeof(c_c0));
    vCmdSeq(0xC1U, c_c1a, sizeof(c_c1a));
    vCmdSeq(0xC3U, c_c3,  sizeof(c_c3));
    vCmdSeq(0xC4U, c_c4a, sizeof(c_c4a));
    vCmdSeq(0xC8U, c_c8,  sizeof(c_c8));
    vCmdSeq(0xD0U, c_d0,  sizeof(c_d0));
    vCmdSeq(0xD7U, c_d7a, sizeof(c_d7a));
    vCmdSeq(0xE6U, c_e6,  sizeof(c_e6));
    vCmdSeq(0xDEU, c_de1, sizeof(c_de1));
    vCmdSeq(0xBBU, c_bbb, sizeof(c_bbb));
    vCmdSeq(0xD7U, c_d7b, sizeof(c_d7b));
    vCmdSeq(0xB7U, c_b7b, sizeof(c_b7b));
    vCmdSeq(0xC1U, c_c1b, sizeof(c_c1b));
    vCmdSeq(0xC2U, c_c2,  sizeof(c_c2));
    vCmdSeq(0xC4U, c_c4b, sizeof(c_c4b));
    vCmdSeq(0xBEU, c_be,  sizeof(c_be));
    vCmdSeq(0xDEU, c_de2, sizeof(c_de2));
    vCmdSeq(0xE5U, c_e5a, sizeof(c_e5a));
    vCmdSeq(0xE5U, c_e5b, sizeof(c_e5b));
    vCmdSeq(0xDEU, c_de0, sizeof(c_de0));
    vCmdSeq(0x35U, c_35,  sizeof(c_35));
    vCmdSeq(0x36U, c_36,  sizeof(c_36));
    vCmdSeq(0x3AU, c_3a,  sizeof(c_3a));
    LCD_CMD_REG = 0x11U; // SLPOUT
    vLcdDelay_ms(120U);
    vCmdSeq(0xDEU, c_de2, sizeof(c_de2));
    vCmdSeq(0xE5U, c_e5a, sizeof(c_e5a));
    vCmdSeq(0xDEU, c_de0, sizeof(c_de0));
    LCD_CMD_REG = 0x29U; // DISPON
    vLcdDelay_ms(10U);
}

static void vInitSt7789v(void)
{
    // Exact verified ST7789V sequence from v2_seg1.bin:0x08009650..0x08009746
    LCD_CMD_REG = 0x11U;
    vLcdDelay_ms(120U);
    LCD_CMD_REG = 0x36U; LCD_DATA_REG = 0x70U;
    LCD_CMD_REG = 0x3AU; LCD_DATA_REG = 0x05U;
    LCD_CMD_REG = 0xB2U;
    LCD_DATA_REG = 0x0CU; LCD_DATA_REG = 0x0CU; LCD_DATA_REG = 0x00U;
    LCD_DATA_REG = 0x33U; LCD_DATA_REG = 0x33U;
    LCD_CMD_REG = 0xB7U; LCD_DATA_REG = 0x35U;
    LCD_CMD_REG = 0xBBU; LCD_DATA_REG = 0x1AU;
    LCD_CMD_REG = 0xC0U; LCD_DATA_REG = 0x2CU;
    LCD_CMD_REG = 0xC2U; LCD_DATA_REG = 0x01U;
    LCD_CMD_REG = 0xC3U; LCD_DATA_REG = 0x0BU;
    LCD_CMD_REG = 0xC4U; LCD_DATA_REG = 0x20U;
    LCD_CMD_REG = 0xC6U; LCD_DATA_REG = 0x0FU;
    LCD_CMD_REG = 0xD0U; LCD_DATA_REG = 0xA4U; LCD_DATA_REG = 0xA1U;
    LCD_CMD_REG = 0x21U; // INVON (ST7789V IPS only)
    LCD_CMD_REG = 0x29U;
    vLcdDelay_ms(10U);
}

void vEl15LcdXmcInit(void)
{
    CRM_AHBEN  |= (1UL << 8);
    CRM_APB2EN |= (1UL << 0) | (1UL << 4) | (1UL << 5) | (1UL << 6); // IOMUX + GPIOC/D/E
    // Release PB7 (XMC_NADV) so USART1_RX (BT module) works (verified v2_seg1:0x0801969E)
    IOMUX_REMAP6 |= (1UL << 27);

    static const uint8_t au8Pd[] = { 0, 1, 4, 5, 7, 12, 14, 15 };
    for (uint32_t i = 0U; i < sizeof(au8Pd); i++) {
        vPinCfg(GPIOD_BASE, au8Pd[i], 0xBU);
    }
    for (uint8_t p = 7U; p <= 10U; p++) {
        vPinCfg(GPIOE_BASE, p, 0xBU);
    }
    vPinCfg(GPIOC_BASE, 8U, 0x3U);

    XMC_BK1CTRL1  = (1UL << 14) | (1UL << 12) | (1UL << 0);
    XMC_BK1TMG1   = (8UL << 0) | (38UL << 8);
    XMC_BK1TMGWR1 = (2UL << 0) | (2UL << 8);

    // Hardware reset pulse on PC8 (v2_seg1:0x08009028..0x08009052)
    GPIO_SCR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(50U);
    GPIO_CLR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(50U);
    GPIO_SCR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(100U);

    uint32_t u32Id1 = u32El15LcdXmcReadId();
    uint32_t u32Id2 = u32El15LcdXmcReadId();
    s_u32LcdId = (u32Id2 != 0UL) ? u32Id2 : u32Id1;

    if (u32Id1 == 0x00858552UL || u32Id2 == 0x00858552UL) {
        vInitSt7789v();
    } else {
        vInitJd9853();
    }
}

void vEl15LcdXmcSetWin(uint16_t u16X0, uint16_t u16Y0, uint16_t u16X1, uint16_t u16Y1)
{
    uint16_t y0 = (uint16_t)(u16Y0 + el15LCD_ROW_OFFSET);
    uint16_t y1 = (uint16_t)(u16Y1 + el15LCD_ROW_OFFSET);
    LCD_CMD_REG  = 0x2AU;
    LCD_DATA_REG = (uint8_t)(u16X0 >> 8);
    LCD_DATA_REG = (uint8_t)(u16X0 & 0xFFU);
    LCD_DATA_REG = (uint8_t)(u16X1 >> 8);
    LCD_DATA_REG = (uint8_t)(u16X1 & 0xFFU);
    LCD_CMD_REG  = 0x2BU;
    LCD_DATA_REG = (uint8_t)(y0 >> 8);
    LCD_DATA_REG = (uint8_t)(y0 & 0xFFU);
    LCD_DATA_REG = (uint8_t)(y1 >> 8);
    LCD_DATA_REG = (uint8_t)(y1 & 0xFFU);
    LCD_CMD_REG  = 0x2CU;
}

void vEl15LcdXmcBlitRgb565(const uint16_t *pu16Px, uint32_t u32Count)
{
    // B-07: 4x unrolled RGB565 blit over 8-bit 8080 XMC bus
    uint32_t i = 0U;
    for (; i + 4U <= u32Count; i += 4U) {
        uint16_t p0 = pu16Px[i];
        uint16_t p1 = pu16Px[i + 1U];
        uint16_t p2 = pu16Px[i + 2U];
        uint16_t p3 = pu16Px[i + 3U];
        LCD_DATA_REG = (uint8_t)(p0 >> 8); LCD_DATA_REG = (uint8_t)(p0 & 0xFFU);
        LCD_DATA_REG = (uint8_t)(p1 >> 8); LCD_DATA_REG = (uint8_t)(p1 & 0xFFU);
        LCD_DATA_REG = (uint8_t)(p2 >> 8); LCD_DATA_REG = (uint8_t)(p2 & 0xFFU);
        LCD_DATA_REG = (uint8_t)(p3 >> 8); LCD_DATA_REG = (uint8_t)(p3 & 0xFFU);
    }
    for (; i < u32Count; i++) {
        uint16_t px = pu16Px[i];
        LCD_DATA_REG = (uint8_t)(px >> 8);
        LCD_DATA_REG = (uint8_t)(px & 0xFFU);
    }
}
