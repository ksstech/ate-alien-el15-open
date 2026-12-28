// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_gfx_strip.h — Zero-heap strip-clipped RGB565 rasterizer (Option A)
#ifndef EL15_GFX_STRIP_H
#define EL15_GFX_STRIP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15LCD_W           320U
#define el15LCD_H           170U
#define el15STRIP_H         16U // 320 * 16 * 2 B = 10,240 B static strip buffer

typedef struct {
    uint16_t *pu16Buf; // RGB565 buffer (u16W * u16H pixels)
    int16_t   i16W;
    int16_t   i16Sy;   // Global Y of strip row 0
    int16_t   i16Sh;   // Strip height
} el15_strip_t;

typedef enum {
    el15FONT_SM = 0, // Aliases Md10x16 (Sm7x12 removed in v0.1.14 for 70+ legibility)
    el15FONT_MD = 1, // 10x16 proportional anti-aliased AvenirNext-DemiBold + keycap icons
    el15FONT_LG = 2, // 14x24 tight-decimal anti-aliased AvenirNext-DemiBold (setpoints / BATT / edit)
    el15FONT_XL = 3, // 18x30 tight-decimal anti-aliased AvenirNext-DemiBold (XL hero V/I/W/DCR)
} el15_font_e;

void vEl15StripFill(el15_strip_t *psSt, uint16_t u16Col);
void vEl15StripRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col);
void vEl15StripDimRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H);
void vEl15StripRectOutline(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col);
void vEl15StripRoundRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col);
void vEl15StripRoundCard(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Fill, uint16_t u16Border);
void vEl15StripVBar(el15_strip_t *psSt, int16_t i16X, int16_t i16Y0, int16_t i16Y1, uint16_t u16Col);
void vEl15StripDashHLine(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, uint16_t u16Col);
void vEl15StripDashVLine(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16H, uint16_t u16Col);
void vEl15StripTriUp(el15_strip_t *psSt, int16_t i16Cx, int16_t i16TipY, int16_t i16H, uint16_t u16Col);
void vEl15StripTriDown(el15_strip_t *psSt, int16_t i16Cx, int16_t i16TipY, int16_t i16H, uint16_t u16Col);
void vEl15StripLine(el15_strip_t *psSt, int16_t i16X0, int16_t i16Y0, int16_t i16X1, int16_t i16Y1, uint16_t u16Col);
void vEl15StripText(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, uint8_t u8Scale);
void vEl15StripBigNum(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, int16_t i16H);
int16_t i16El15StripMeasureAa(const char *pcStr, el15_font_e eFont);
void vEl15StripTextAa(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont);
void vEl15StripTextRightAa(el15_strip_t *psSt, int16_t i16RightX, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont);
void vEl15StripTextCenterAa(el15_strip_t *psSt, int16_t i16Cx, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont);

#ifdef __cplusplus
}
#endif

#endif // EL15_GFX_STRIP_H
