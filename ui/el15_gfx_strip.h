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

void vEl15StripFill(el15_strip_t *psSt, uint16_t u16Col);
void vEl15StripRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col);
void vEl15StripRectOutline(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col);
void vEl15StripVBar(el15_strip_t *psSt, int16_t i16X, int16_t i16Y0, int16_t i16Y1, uint16_t u16Col);
void vEl15StripLine(el15_strip_t *psSt, int16_t i16X0, int16_t i16Y0, int16_t i16X1, int16_t i16Y1, uint16_t u16Col);
void vEl15StripText(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, uint8_t u8Scale);
// Crisp thick-stroked instrument digits ('0'-'9', '.', '-', ' ', 'V', 'A', 'W', 'C'), u16H in [20..44]
void vEl15StripBigNum(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, int16_t i16H);

#ifdef __cplusplus
}
#endif

#endif // EL15_GFX_STRIP_H
