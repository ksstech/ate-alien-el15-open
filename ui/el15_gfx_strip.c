// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_gfx_strip.c — Zero-heap strip-clipped RGB565 primitives
#include "el15_gfx_strip.h"
#include "el15_font5x7.h"
#include "el15_fonts.h"

#include <stddef.h>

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

void vEl15StripDimRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H)
{
    if (!psSt || !psSt->pu16Buf || i16W <= 0 || i16H <= 0) return;
    int16_t x0 = (i16X < 0) ? 0 : i16X;
    int16_t x1 = (i16X + i16W > psSt->i16W) ? psSt->i16W : (int16_t)(i16X + i16W);
    int16_t y0 = (i16Y < psSt->i16Sy) ? psSt->i16Sy : i16Y;
    int16_t y1 = (i16Y + i16H > psSt->i16Sy + psSt->i16Sh) ? (int16_t)(psSt->i16Sy + psSt->i16Sh) : (int16_t)(i16Y + i16H);
    for (int16_t y = y0; y < y1; y++) {
        uint16_t *puRow = &psSt->pu16Buf[(int32_t)(y - psSt->i16Sy) * psSt->i16W];
        for (int16_t x = x0; x < x1; x++) {
            puRow[x] = (uint16_t)((puRow[x] >> 2) & 0x39E7U); // 25% brightness scrim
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

void vEl15StripDashHLine(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, uint16_t u16Col)
{
    if (!psSt || i16W <= 0) return;
    if (i16Y < psSt->i16Sy || i16Y >= psSt->i16Sy + psSt->i16Sh) return;
    for (int16_t dx = 0; dx < i16W; dx = (int16_t)(dx + 5)) {
        int16_t seg = (dx + 2 <= i16W) ? 2 : (int16_t)(i16W - dx);
        vEl15StripRect(psSt, (int16_t)(i16X + dx), i16Y, seg, 1, u16Col);
    }
}

void vEl15StripDashVLine(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16H, uint16_t u16Col)
{
    if (!psSt || i16H <= 0 || i16X < 0 || i16X >= psSt->i16W) return;
    for (int16_t dy = 0; dy < i16H; dy = (int16_t)(dy + 5)) {
        int16_t seg = (dy + 2 <= i16H) ? 2 : (int16_t)(i16H - dy);
        vEl15StripRect(psSt, i16X, (int16_t)(i16Y + dy), 1, seg, u16Col);
    }
}

void vEl15StripTriUp(el15_strip_t *psSt, int16_t i16Cx, int16_t i16TipY, int16_t i16H, uint16_t u16Col)
{
    for (int16_t r = 0; r < i16H; r++) {
        vEl15StripRect(psSt, (int16_t)(i16Cx - r), (int16_t)(i16TipY + r), (int16_t)(r * 2 + 1), 1, u16Col);
    }
}

void vEl15StripTriDown(el15_strip_t *psSt, int16_t i16Cx, int16_t i16TipY, int16_t i16H, uint16_t u16Col)
{
    for (int16_t r = 0; r < i16H; r++) {
        vEl15StripRect(psSt, (int16_t)(i16Cx - r), (int16_t)(i16TipY - r), (int16_t)(r * 2 + 1), 1, u16Col);
    }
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

void vEl15StripRoundRect(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Col)
{
    if (!psSt || i16W < 4 || i16H < 4) {
        vEl15StripRect(psSt, i16X, i16Y, i16W, i16H, u16Col);
        return;
    }
    vEl15StripRect(psSt, (int16_t)(i16X + 1), i16Y, (int16_t)(i16W - 2), 1, u16Col);
    vEl15StripRect(psSt, i16X, (int16_t)(i16Y + 1), i16W, (int16_t)(i16H - 2), u16Col);
    vEl15StripRect(psSt, (int16_t)(i16X + 1), (int16_t)(i16Y + i16H - 1), (int16_t)(i16W - 2), 1, u16Col);
}

void vEl15StripRoundCard(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, int16_t i16W, int16_t i16H, uint16_t u16Fill, uint16_t u16Border)
{
    vEl15StripRoundRect(psSt, i16X, i16Y, i16W, i16H, u16Border);
    if (i16W > 2 && i16H > 2) {
        vEl15StripRoundRect(psSt, (int16_t)(i16X + 1), (int16_t)(i16Y + 1), (int16_t)(i16W - 2), (int16_t)(i16H - 2), u16Fill);
    }
}

void vEl15StripText(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, uint8_t u8Scale)
{
    if (!psSt || !pcStr || u8Scale == 0U) return;
    int16_t i16H = (int16_t)(7 * u8Scale);
    // Reject glyphs completely outside current horizontal strip
    if (i16Y + i16H <= psSt->i16Sy || i16Y >= psSt->i16Sy + psSt->i16Sh) return;

    int16_t i16CurX = i16X;
    for (const uint8_t *p = (const uint8_t *)pcStr; *p; p++) {
        uint8_t u8Idx = (uint8_t)('?' - 0x20U);
        if (p[0] == 0xC2U && p[1] == 0xB0U) {
            u8Idx = el15GLYPH_DEG; p++;
        } else if (p[0] == 0xCEU && p[1] == 0xA9U) {
            u8Idx = el15GLYPH_OHM; p++;
        } else if (p[0] == 0xC2U && p[1] == 0xB5U) {
            u8Idx = el15GLYPH_MU; p++;
        } else if (p[0] == 0xC2U && p[1] == 0xB1U) {
            u8Idx = el15GLYPH_PM; p++;
        } else if (p[0] >= 0x20U && p[0] <= 0x7EU) {
            u8Idx = (uint8_t)(p[0] - 0x20U);
        }
        const uint8_t *pu8Col = s_au8Font5x7[u8Idx];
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

// 7-segment masks: bit0=A(top), 1=B(TR), 2=C(BR), 3=D(bot), 4=E(BL), 5=F(TL), 6=G(mid)
static const uint8_t s_au8Seg7[10] = {
    0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U, 0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU
};

void vEl15StripBigNum(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, int16_t i16H)
{
    if (!psSt || !pcStr || i16H < 16) return;
    if (i16Y + i16H <= psSt->i16Sy || i16Y >= psSt->i16Sy + psSt->i16Sh) return;

    int16_t t  = (i16H >= 32) ? 4 : 3;
    int16_t w  = (int16_t)((i16H * 58) / 100);
    int16_t mh = (int16_t)(i16H / 2);
    int16_t cx = i16X;

    for (const char *p = pcStr; *p; p++) {
        char c = *p;
        if (c >= '0' && c <= '9') {
            uint8_t m = s_au8Seg7[c - '0'];
            if (m & 0x01U) vEl15StripRect(psSt, (int16_t)(cx + 1), i16Y, (int16_t)(w - 2), t, u16Col);
            if (m & 0x02U) vEl15StripRect(psSt, (int16_t)(cx + w - t), (int16_t)(i16Y + 1), t, (int16_t)(mh - 1), u16Col);
            if (m & 0x04U) vEl15StripRect(psSt, (int16_t)(cx + w - t), (int16_t)(i16Y + mh), t, (int16_t)(i16H - mh - 1), u16Col);
            if (m & 0x08U) vEl15StripRect(psSt, (int16_t)(cx + 1), (int16_t)(i16Y + i16H - t), (int16_t)(w - 2), t, u16Col);
            if (m & 0x10U) vEl15StripRect(psSt, cx, (int16_t)(i16Y + mh), t, (int16_t)(i16H - mh - 1), u16Col);
            if (m & 0x20U) vEl15StripRect(psSt, cx, (int16_t)(i16Y + 1), t, (int16_t)(mh - 1), u16Col);
            if (m & 0x40U) vEl15StripRect(psSt, (int16_t)(cx + 1), (int16_t)(i16Y + mh - (t / 2)), (int16_t)(w - 2), t, u16Col);
            cx = (int16_t)(cx + w + 5);
        } else if (c == '.') {
            vEl15StripRect(psSt, (int16_t)(cx + 1), (int16_t)(i16Y + i16H - t - 1), (int16_t)(t + 1), (int16_t)(t + 1), u16Col);
            cx = (int16_t)(cx + t + 5);
        } else if (c == '-') {
            vEl15StripRect(psSt, (int16_t)(cx + 2), (int16_t)(i16Y + mh - (t / 2)), (int16_t)(w - 4), t, u16Col);
            cx = (int16_t)(cx + w + 4);
        } else if (c == ' ') {
            cx = (int16_t)(cx + 7);
        } else {
            char acOne[2] = { c, '\0' };
            uint8_t sc = (i16H >= 32) ? 3U : 2U;
            vEl15StripText(psSt, cx, (int16_t)(i16Y + i16H - (int16_t)(7 * sc)), acOne, u16Col, sc);
            cx = (int16_t)(cx + (int16_t)(6 * sc) + 2);
        }
        if (cx >= psSt->i16W) break;
    }
}

static inline uint16_t u16Blend2(uint16_t u16Bg, uint16_t u16Fg, uint8_t u8A)
{
    if (u8A == 3U) return u16Fg;
    uint32_t br = (u16Bg >> 11) & 0x1FU, bg = (u16Bg >> 5) & 0x3FU, bb = u16Bg & 0x1FU;
    uint32_t fr = (u16Fg >> 11) & 0x1FU, fg = (u16Fg >> 5) & 0x3FU, fb = u16Fg & 0x1FU;
    uint32_t w  = (u8A == 2U) ? 2U : 1U;
    uint32_t iw = 3U - w;
    uint32_t r  = (fr * w + br * iw + 1U) / 3U;
    uint32_t g  = (fg * w + bg * iw + 1U) / 3U;
    uint32_t b  = (fb * w + bb * iw + 1U) / 3U;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static const el15_aafont_t *psSelectFont(el15_font_e eFont)
{
    if (eFont == el15FONT_XL) return &s_sFontXl18x30;
    if (eFont == el15FONT_LG) return &s_sFontLg14x24;
    return &s_sFontMd10x16;
}

static uint8_t u8DecodeGlyph(const uint8_t **pp, el15_font_e eFont)
{
    const uint8_t *p = *pp;
    uint8_t u8Idx = (uint8_t)('?' - 0x20U);
    if (eFont == el15FONT_LG || eFont == el15FONT_XL) {
        // Lg14x24 table: "0123456789.- VAWmΩ°C"
        static const char acLg[] = "0123456789.- VAWm";
        if (p[0] == 0xCEU && p[1] == 0xA9U) { *pp += 2; return 17U; } // Ω
        if (p[0] == 0xC2U && p[1] == 0xB0U) { *pp += 2; return 18U; } // °
        if (p[0] == 'C')                    { *pp += 1; return 19U; }
        for (uint8_t i = 0U; acLg[i]; i++) {
            if ((uint8_t)acLg[i] == p[0]) { *pp += 1; return i; }
        }
        *pp += 1;
        return 12U; // space fallback
    }
    if (p[0] == 0xC2U && p[1] == 0xB0U) { *pp += 2; return 95U; } // °
    if (p[0] == 0xCEU && p[1] == 0xA9U) { *pp += 2; return 96U; } // Ω
    if (p[0] == 0xC2U && p[1] == 0xB5U) { *pp += 2; return 97U; } // µ
    if (p[0] == 0xC2U && p[1] == 0xB1U) { *pp += 2; return 98U; } // ±
    // Physical EL15 keycap icons (3-byte UTF-8: ▲ ▼ ◀ ▶ ↩ ⚙ ⌂ ⏻)
    if (p[0] == 0xE2U && p[1] == 0x96U && p[2] == 0xB2U) { *pp += 3; return 99U; }  // ▲
    if (p[0] == 0xE2U && p[1] == 0x96U && p[2] == 0xBCU) { *pp += 3; return 100U; } // ▼
    if (p[0] == 0xE2U && p[1] == 0x97U && p[2] == 0x80U) { *pp += 3; return 101U; } // ◀
    if (p[0] == 0xE2U && p[1] == 0x96U && p[2] == 0xB6U) { *pp += 3; return 102U; } // ▶
    if (p[0] == 0xE2U && p[1] == 0x86U && p[2] == 0xA9U) { *pp += 3; return 103U; } // ↩
    if (p[0] == 0xE2U && p[1] == 0x9AU && p[2] == 0x99U) { *pp += 3; return 104U; } // ⚙
    if (p[0] == 0xE2U && p[1] == 0x8CU && p[2] == 0x82U) { *pp += 3; return 105U; } // ⌂
    if (p[0] == 0xE2U && p[1] == 0x8FU && p[2] == 0xBBU) { *pp += 3; return 106U; } // ⏻
    if (p[0] >= 0x20U && p[0] <= 0x7EU) { u8Idx = (uint8_t)(p[0] - 0x20U); }
    *pp += 1;
    return u8Idx;
}

int16_t i16El15StripMeasureAa(const char *pcStr, el15_font_e eFont)
{
    if (!pcStr) return 0;
    const el15_aafont_t *psF = psSelectFont(eFont);
    int16_t i16W = 0;
    const uint8_t *p = (const uint8_t *)pcStr;
    while (*p) {
        uint8_t u8Idx = u8DecodeGlyph(&p, eFont);
        if (psF->pu8Adv && u8Idx < psF->u8Count) {
            i16W = (int16_t)(i16W + (int16_t)psF->pu8Adv[u8Idx]);
        } else {
            i16W = (int16_t)(i16W + (int16_t)psF->u8W);
        }
    }
    return i16W;
}

void vEl15StripTextAa(el15_strip_t *psSt, int16_t i16X, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont)
{
    if (!psSt || !psSt->pu16Buf || !pcStr) return;
    const el15_aafont_t *psF = psSelectFont(eFont);
    if (i16Y + (int16_t)psF->u8H <= psSt->i16Sy || i16Y >= psSt->i16Sy + psSt->i16Sh) return;

    int16_t i16RowStart = (psSt->i16Sy > i16Y) ? (int16_t)(psSt->i16Sy - i16Y) : 0;
    int16_t i16RowEnd   = (int16_t)(psSt->i16Sy + psSt->i16Sh - i16Y);
    if (i16RowEnd > (int16_t)psF->u8H) i16RowEnd = (int16_t)psF->u8H;

    uint32_t u32GlyphSz = (uint32_t)psF->u8H * psF->u8RowBytes;
    int16_t  i16CurX    = i16X;
    const uint8_t *p    = (const uint8_t *)pcStr;
    while (*p && i16CurX < psSt->i16W) {
        uint8_t u8Idx = u8DecodeGlyph(&p, eFont);
        uint8_t u8Left = (psF->pu8Left && u8Idx < psF->u8Count) ? psF->pu8Left[u8Idx] : 0U;
        uint8_t u8Adv  = (psF->pu8Adv  && u8Idx < psF->u8Count) ? psF->pu8Adv[u8Idx]  : psF->u8W;
        if (i16CurX + (int16_t)psF->u8W > 0 && u8Idx < psF->u8Count) {
            const uint8_t *pu8G = &psF->pu8Data[(uint32_t)u8Idx * u32GlyphSz];
            for (int16_t r = i16RowStart; r < i16RowEnd; r++) {
                const uint8_t *pu8Row = &pu8G[(uint32_t)r * psF->u8RowBytes];
                uint16_t *pu16Dst = &psSt->pu16Buf[(int32_t)(i16Y + r - psSt->i16Sy) * psSt->i16W];
                for (int16_t c = (int16_t)u8Left; c < (int16_t)psF->u8W; c++) {
                    int16_t px = (int16_t)(i16CurX + c - (int16_t)u8Left);
                    if (px < 0 || px >= psSt->i16W) continue;
                    uint8_t u8A = (pu8Row[c >> 2] >> ((c & 3) * 2)) & 3U;
                    if (u8A != 0U) {
                        pu16Dst[px] = u16Blend2(pu16Dst[px], u16Col, u8A);
                    }
                }
            }
        }
        i16CurX = (int16_t)(i16CurX + (int16_t)u8Adv);
    }
}

void vEl15StripTextRightAa(el15_strip_t *psSt, int16_t i16RightX, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont)
{
    int16_t w = i16El15StripMeasureAa(pcStr, eFont);
    vEl15StripTextAa(psSt, (int16_t)(i16RightX - w), i16Y, pcStr, u16Col, eFont);
}

void vEl15StripTextCenterAa(el15_strip_t *psSt, int16_t i16Cx, int16_t i16Y, const char *pcStr, uint16_t u16Col, el15_font_e eFont)
{
    int16_t w = i16El15StripMeasureAa(pcStr, eFont);
    vEl15StripTextAa(psSt, (int16_t)(i16Cx - w / 2), i16Y, pcStr, u16Col, eFont);
}
