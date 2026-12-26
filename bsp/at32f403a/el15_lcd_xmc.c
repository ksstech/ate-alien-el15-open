// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_lcd_xmc.c — Direct 8-bit 8080 Parallel XMC ST7789 driver
// Verified against v2_seg1.bin:0x08008F7C..0x08009758 and 0x08019608..0x080197BC.
#include "el15_lcd_xmc.h"
#include "at32_regs.h"

#define LCD_CMD_REG   (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_CMD_ADDR)
#define LCD_DATA_REG  (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_DATA_ADDR)

#define XMC_BK1CTRL1  REG32(0xA0000000UL)
#define XMC_BK1TMG1   REG32(0xA0000004UL)
#define XMC_BK1TMGWR1 REG32(0xA0000104UL)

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

void vEl15LcdXmcCmd(uint8_t u8Cmd)
{
    LCD_CMD_REG = u8Cmd;
}

void vEl15LcdXmcData8(uint8_t u8Dat)
{
    LCD_DATA_REG = u8Dat;
}

uint32_t u32El15LcdXmcReadId(void)
{
    // Matches v2_seg1 @ 0x08009344..0x08009366 (RDDID 0x04, 4 reads, mask 24-bit)
    LCD_CMD_REG = 0x04U;
    uint32_t u32Id = ((uint32_t)LCD_DATA_REG << 24);
    u32Id |= ((uint32_t)LCD_DATA_REG << 16);
    u32Id |= ((uint32_t)LCD_DATA_REG << 8);
    u32Id |= (uint32_t)LCD_DATA_REG;
    return u32Id & 0x00FFFFFFUL;
}

void vEl15LcdXmcInit(void)
{
    // Enable XMC (AHB bit 8) and GPIOC/D/E (APB2 bits 4,5,6)
    CRM_AHBEN  |= (1UL << 8);
    CRM_APB2EN |= (1UL << 4) | (1UL << 5) | (1UL << 6);

    // XMC 8-bit 8080 pins: PD0/1/4/5/7/12/14/15, PE7..10 as AF PP 50 MHz (0xB)
    static const uint8_t au8Pd[] = { 0, 1, 4, 5, 7, 12, 14, 15 };
    for (uint32_t i = 0U; i < sizeof(au8Pd); i++) {
        vPinCfg(GPIOD_BASE, au8Pd[i], 0xBU);
    }
    for (uint8_t p = 7U; p <= 10U; p++) {
        vPinCfg(GPIOE_BASE, p, 0xBU);
    }
    // PC8 = LCD RST push-pull output
    vPinCfg(GPIOC_BASE, 8U, 0x3U);

    // XMC Bank 1 Subbank 1: 8-bit SRAM, WREN=1, EXM=1, read(aset=8,dset=38), write(aset=2,dset=2)
    XMC_BK1CTRL1  = (1UL << 14) | (1UL << 12) | (1UL << 0);
    XMC_BK1TMG1   = (8UL << 0) | (38UL << 8);
    XMC_BK1TMGWR1 = (2UL << 0) | (2UL << 8);

    // Hardware reset pulse on PC8 (matches v2_seg1:0x08009028..0x08009052)
    GPIO_SCR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(20U);
    GPIO_CLR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(20U);
    GPIO_SCR(GPIOC_BASE) = (1UL << 8);
    vLcdDelay_ms(50U);

    // ST7789V 320x170 landscape init (matches v2_seg1:0x08009650..0x08009746)
    LCD_CMD_REG = 0x11U; // SLPOUT
    vLcdDelay_ms(120U);

    LCD_CMD_REG = 0x36U; LCD_DATA_REG = 0x70U; // MADCTL: 320x170 landscape
    LCD_CMD_REG = 0x3AU; LCD_DATA_REG = 0x05U; // COLMOD: 16-bit RGB565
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
    LCD_CMD_REG = 0x21U; // INVON (IPS panel)
    LCD_CMD_REG = 0x29U; // DISPON
    vLcdDelay_ms(10U);
}

void vEl15LcdXmcSetWin(uint16_t u16X0, uint16_t u16Y0, uint16_t u16X1, uint16_t u16Y1)
{
    // Verified v2_seg1:0x08008F7C..0x080093CC: landscape X=0..319, Y=(0..169)+35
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
    // Matches v2_seg1 @ 0x0800974C: high byte then low byte to 0x60020000
    for (uint32_t i = 0U; i < u32Count; i++) {
        uint16_t px = pu16Px[i];
        LCD_DATA_REG = (uint8_t)(px >> 8);
        LCD_DATA_REG = (uint8_t)(px & 0xFFU);
    }
}
