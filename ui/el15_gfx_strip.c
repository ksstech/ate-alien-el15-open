// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_gfx_strip.c — Zero-heap strip-clipped RGB565 primitives
#include "el15_gfx_strip.h"
#include "el15_font5x7.h"

static inline void vPlot(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, uint16_t u16Col)
{
    if (i16X < 0 || i16X >= psSt->i16W) return;
    int16_t i16Ly = (int16_t)(i16Y - psSt->i16Sy);
    if (i16Ly < 0 || i16Ly >= psSt->i16Sh) return;
    psSt->pu16Buf[(int32_t)i16Ly * psSt->i16W + i16X] = u16Col;
}

void vEl15StripFill(el15_strip_t *psSt, uint16_t u16Col)
{
    if (!psSt || !psSt->pu16Buf) return;
    int32_t i32N = (int32_t)psSt->i16W * psSt->i16Sh;
    for (int32_t i = 0; i < i32N; i++) {
        psSt->pu16Buf[i] = u16Col;
    }
}

void vEl15StripRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col)
{
    if (!psSt || !psSt->pu16Buf || i16W <= 0 || i16H <= 0) return;
    int16_t x0 = (i16X < 0) ? 0 : i16X;
    int16_t x1 = (i16X + i16W > psSt->i16W) ? psSt->i16W : (int16_t)(i16X + i16W);
    int16_t y0 = (i16Y < psSt->i16Sy) ? psSt->i16Sy : i16Y;
    int16_t y1 = (i16Y + i16H > psSt->i16Sy + psSt->i16Sh) ? (int16_t)(psSt->i16Sy + psSt->i16Sh) : (int16_t)(i16Y + i16H);
    for (int16_t y = y0; y < y1; y++) {
        uint16_t *puRow = &psSt->pu16Buf[(int32_t)(y - psSt->i16Sy) * psSt->i16W];
        for (int16_t x = x0; x < x1; x++) {
            puRow[x] = u16Col;
        }
    }
}

void vEl15StripVBar(el15_strip_t *psSt, int16_t i16X, int16_t i16Y0, int16_t i16Y1, uint16_t u16Col)
{
    if (i16Y0 > i16Y1) {
        int16_t t = i16Y0; i16Y0 = i16Y1; i16Y1 = t;
    }
    vEl15StripRect(psSt, i16X, i16Y0, 1, (int16_t)(i16Y1 - i16Y0 + 1), u16Col);
}

void vEl15StripLine(el15_strip_t *psSt, int16_t i16X0, int16_t i16Y0, int16_t i16X1, int16_t i16Y1, uint16_t u16Col)
{
    if (!psSt || !psSt->pu16Buf) return;
    int16_t dx = (i16X1 >= i16X0) ? (int16_t)(i16X1 - i16X0) : (int16_t)(i16X0 - i16X1);
    int16_t dy = (i16Y1 >= i16Y0) ? (int16_t)(i16Y1 - i16Y0) : (int16_t)(i16Y0 - i16Y1);
    int16_t sx = (i16X0 < i16X1) ? 1 : -1;
    int16_t sy = (i16Y0 < i16Y1) ? 1 : -1;
    int16_t err = (int16_t)(dx - dy);
    for (;;) {
        vPlot(psSt, i16X0, i16Y0, u16Col);
        if (i16X0 == i16X1 && i16Y0 == i16Y1) break;
        int16_t e2 = (int16_t)(err * 2);
        if (e2 > -dy) { err = (int16_t)(err - dy); i16X0 = (int16_t)(i16X0 + sx); }
        if (e2 < dx)  { err = (int16_t)(err + dx); i16Y0 = (int16_t)(i16Y0 + sy); }
    }
}

void vEl15StripRectOutline(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col)
{
    if (!psSt || i16W <= 0 || i16H <= 0) return;
    vEl15StripRect(psSt, i16X, i16Y, i16W, 1, u16Col);
    vEl15StripRect(psSt, i16X, (int16_t)(i16Y + i16H - 1), i16W, 1, u16Col);
    vEl15StripRect(psSt, i16X, i16Y, 1, i16H, u16Col);
    vEl15StripRect(psSt, (int16_t)(i16X + i16W - 1), i16Y, 1, i16H, u16Col);
}

void vEl15StripText(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, uint8_t u8Scale)
{
    if (!psSt || !pcStr || u8Scale == 0U) return;
    int16_t i16H = (int16_t)(7 * u8Scale);
    // Reject glyphs completely outside current horizontal strip
    if (i16Y + i16H <= psSt->i16Sy || i16Y >= psSt->i16Sy + psSt->i16Sh) return;

    int16_t i16CurX = i16X;
    for (const char *p = pcStr; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32U);
        if (c < 0x20U || c > 0x5FU) c = '?';
        const uint8_t *pu8Col = s_au8Font5x7[c - 0x20U];
        for (int16_t col = 0; col < 5; col++) {
            uint8_t u8Bits = pu8Col[col];
            if (u8Bits == 0U) continue;
            for (int16_t row = 0; row < 7; row++) {
                if (u8Bits & (1U << row)) {
                    vEl15StripRect(psSt,
                                   (int16_t)(i16CurX + col * (int16_t)u8Scale),
                                   (int16_t)(i16Y + row * (int16_t)u8Scale),
                                   (int16_t)u8Scale, (int16_t)u8Scale, u16Col);
                }
            }
        }
        i16CurX = (int16_t)(i16CurX + 6 * (int16_t)u8Scale);
        if (i16CurX >= psSt->i16W) break;
    }
}
