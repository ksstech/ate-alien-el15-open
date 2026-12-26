// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_lcd_xmc.c — Direct 8-bit 8080 Parallel XMC ST7789 driver
#include "el15_lcd_xmc.h"

#define LCD_CMD_REG  (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_CMD_ADDR)
#define LCD_DATA_REG (*(volatile uint8_t *)(uintptr_t)el15LCD_XMC_DATA_ADDR)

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

void vEl15LcdXmcSetWin(uint16_t u16X0, uint16_t u16Y0, uint16_t u16X1, uint16_t u16Y1)
{
    // Matches v2_seg1 @ 0x08009392..0x080093CC (0x2A CASET, 0x2B RASET, 0x2C RAMWR)
    uint16_t x0 = (uint16_t)(u16X0 + el15LCD_COL_OFFSET);
    uint16_t x1 = (uint16_t)(u16X1 + el15LCD_COL_OFFSET);
    LCD_CMD_REG  = 0x2AU;
    LCD_DATA_REG = (uint8_t)(x0 >> 8);
    LCD_DATA_REG = (uint8_t)(x0 & 0xFFU);
    LCD_DATA_REG = (uint8_t)(x1 >> 8);
    LCD_DATA_REG = (uint8_t)(x1 & 0xFFU);
    LCD_CMD_REG  = 0x2BU;
    LCD_DATA_REG = (uint8_t)(u16Y0 >> 8);
    LCD_DATA_REG = (uint8_t)(u16Y0 & 0xFFU);
    LCD_DATA_REG = (uint8_t)(u16Y1 >> 8);
    LCD_DATA_REG = (uint8_t)(u16Y1 & 0xFFU);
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
