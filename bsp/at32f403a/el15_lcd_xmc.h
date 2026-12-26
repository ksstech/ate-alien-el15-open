// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_lcd_xmc.h — Direct 8-bit 8080 Parallel XMC ST7789 LCD driver (Option A)
// Verified addresses from v2_seg1.bin (0x080092C0..0x08009758):
//   CMD = 0x60000000, DATA = 0x60020000, col offset = +35, TMR3_CH4 (PC9) BL PWM
#ifndef EL15_LCD_XMC_H
#define EL15_LCD_XMC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15LCD_XMC_CMD_ADDR    0x60000000UL
#define el15LCD_XMC_DATA_ADDR   0x60020000UL
#define el15LCD_ROW_OFFSET      35U // +35 Y offset in 320x170 landscape (MADCTL=0x70, v2_seg1:0x08008F82)

void     vEl15LcdXmcInit(void);
void     vEl15LcdXmcCmd(uint8_t u8Cmd);
void     vEl15LcdXmcData8(uint8_t u8Dat);
uint32_t u32El15LcdXmcReadId(void);
uint32_t u32El15LcdXmcGetCachedId(void);
void     vEl15LcdXmcSetWin(uint16_t u16X0, uint16_t u16Y0, uint16_t u16X1, uint16_t u16Y1);
void     vEl15LcdXmcBlitRgb565(const uint16_t *pu16Px, uint32_t u32Count);

#ifdef __cplusplus
}
#endif

#endif // EL15_LCD_XMC_H
