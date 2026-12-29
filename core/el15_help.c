// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_help.c — 9-category BPE-compressed SCPI & Focus Help reference (0 B SRAM, 0 B heap)
// Compressed tables generated deterministically by tools/gen_help_bpe.py into el15_help_data.h.
#define EL15_HELP_DEFINE_TABLES
#include "el15_help.h"

#include <stddef.h>

// G-04 / P3-2: Compile-time guarantee that caller decode buffers fit every BPE line, card & body line + NUL
_Static_assert(el15HELP_LINE_BUF_SZ > el15HELP_MAX_LINE_LEN, "el15HELP_LINE_BUF_SZ too small");
_Static_assert(el15HELP_CARD_BUF_SZ > el15HELP_MAX_CARD_LEN, "el15HELP_CARD_BUF_SZ too small");
_Static_assert(el15HELP_BODY_LINE_BUF_SZ > el15HELP_MAX_BODY_LINE_LEN, "el15HELP_BODY_LINE_BUF_SZ too small");

static const el15_help_topic_t kTopics[el15HELP_TOPIC_COUNT] = {
    { "ieee", "IEEE / *",  "*IDN *RST",   0U, 14U },
    { "load", "LOAD/MODE", "INP CC/CV",   1U, 20U },
    { "prot", "PROTECT",   "OVP OCP OPP", 2U, 14U },
    { "meas", "MEASURE",   "MEAS FETCh",  3U, 14U },
    { "prof", "PROFILES",  "P0..P7 NVS",  4U, 13U },
    { "disp", "DISPLAY",   "BL Saver",    5U, 12U },
    { "syst", "SYSTEM",    "BLE Fan",     6U, 16U },
    { "log",  "LOG/SENS",  "4W SPS Logs", 7U, 19U },
    { "syn",  "SYNTAX",    "Err & DIAG",  8U, 17U },
};

static size_t xBpeDecodeNul(const uint8_t *pu8Src, char *pcDst, size_t xDstCap)
{
    static const char k_acUtf8[8][4] = { "▲", "▼", "◀", "▶", "↩", "⚙", "⌂", "⏻" };
    if (!pu8Src || !pcDst || xDstCap == 0U) return 0U;
    size_t xOut = 0U;
    uint8_t au8Stk[32];
    for (const uint8_t *p = pu8Src; *p != 0U; p++) {
        uint8_t u8Sp = 0U;
        au8Stk[u8Sp++] = *p;
        while (u8Sp > 0U) {
            uint8_t u8B = au8Stk[--u8Sp];
            if (u8B < 0x80U) {
                if (xOut + 1U < xDstCap) pcDst[xOut++] = (char)u8B;
            } else if (u8B >= 0xF8U) {
                const char *s = k_acUtf8[u8B - 0xF8U];
                while (*s && xOut + 1U < xDstCap) pcDst[xOut++] = *s++;
            } else {
                uint8_t u8Idx = (uint8_t)(u8B - 0x80U);
                if (u8Idx < el15BPE_RULE_COUNT && u8Sp + 2U <= sizeof(au8Stk)) {
                    au8Stk[u8Sp++] = k_au8BpeRight[u8Idx];
                    au8Stk[u8Sp++] = k_au8BpeLeft[u8Idx];
                }
            }
        }
    }
    pcDst[xOut] = '\0';
    return xOut;
}

static bool bTagVisible(uint8_t u8Tag, bool bDiagUnlocked, uint8_t *pu8Style)
{
    uint8_t u8Sty = el15HSTY_BODY;
    uint8_t u8Sec = 0U;
    switch (u8Tag) {
    case 'H': u8Sty = el15HSTY_HEAD; u8Sec = 0U; break;
    case 'C': u8Sty = el15HSTY_CODE; u8Sec = 0U; break;
    case 'B': u8Sty = el15HSTY_BODY; u8Sec = 0U; break;
    case '1': u8Sty = el15HSTY_HEAD; u8Sec = 1U; break;
    case '2': u8Sty = el15HSTY_CODE; u8Sec = 1U; break;
    case '3': u8Sty = el15HSTY_HEAD; u8Sec = 2U; break;
    case '4': u8Sty = el15HSTY_BODY; u8Sec = 2U; break;
    default:  break;
    }
    if (pu8Style) *pu8Style = u8Sty;
    if (u8Sec == 1U) return bDiagUnlocked;
    if (u8Sec == 2U) return !bDiagUnlocked;
    return true;
}

static bool bStrEqCi(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'a' && *a <= 'z') ? (char)(*a - 32) : *a;
        char cb = (*b >= 'a' && *b <= 'z') ? (char)(*b - 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

uint8_t u8El15HelpTopicCount(void)
{
    return el15HELP_TOPIC_COUNT;
}

const el15_help_topic_t *psEl15HelpTopic(uint8_t u8Idx)
{
    return (u8Idx < el15HELP_TOPIC_COUNT) ? &kTopics[u8Idx] : NULL;
}

int iEl15HelpFindTopic(const char *pcIdOrTitle)
{
    if (!pcIdOrTitle || !pcIdOrTitle[0]) return -1;
    for (uint8_t i = 0U; i < el15HELP_TOPIC_COUNT; i++) {
        if (bStrEqCi(kTopics[i].pcId, pcIdOrTitle) || bStrEqCi(kTopics[i].pcTitle, pcIdOrTitle)) {
            return (int)i;
        }
    }
    return -1;
}

uint8_t u8El15HelpVisibleCount(uint8_t u8TopicIdx, bool bDiagUnlocked)
{
    if (u8TopicIdx >= el15HELP_TOPIC_COUNT) return 0U;
    const el15_help_topic_t *t = &kTopics[u8TopicIdx];
    const uint8_t *p = &k_au8ScpiHelpBlob[k_au16ScpiTopicOff[t->u16BlobOff]];
    uint8_t u8Cnt = 0U;
    for (uint8_t i = 0U; i < t->u8LineCount; i++) {
        if (bTagVisible(*p, bDiagUnlocked, NULL)) u8Cnt++;
        while (*p) p++;
        p++;
    }
    return u8Cnt;
}

size_t xEl15HelpVisibleLine(uint8_t u8TopicIdx, bool bDiagUnlocked, uint8_t u8VisIdx,
                            uint8_t *pu8Style, char *pcOut, size_t xOutCap)
{
    if (u8TopicIdx >= el15HELP_TOPIC_COUNT || !pcOut || xOutCap == 0U) return 0U;
    const el15_help_topic_t *t = &kTopics[u8TopicIdx];
    const uint8_t *p = &k_au8ScpiHelpBlob[k_au16ScpiTopicOff[t->u16BlobOff]];
    uint8_t u8Seen = 0U;
    for (uint8_t i = 0U; i < t->u8LineCount; i++) {
        uint8_t u8Sty = el15HSTY_BODY;
        if (bTagVisible(*p, bDiagUnlocked, &u8Sty)) {
            if (u8Seen == u8VisIdx) {
                if (pu8Style) *pu8Style = u8Sty;
                return xBpeDecodeNul(p + 1, pcOut, xOutCap);
            }
            u8Seen++;
        }
        while (*p) p++;
        p++;
    }
    pcOut[0] = '\0';
    return 0U;
}

uint8_t u8El15HelpFocusCardCount(void)
{
    return (uint8_t)el15HELP_FOCUS_COUNT;
}

size_t xEl15HelpFocusCard(uint8_t u8CardIdx, char *pcBuf, size_t xBufCap, const char **ppcBody)
{
    if (!pcBuf || xBufCap == 0U || u8CardIdx >= el15HELP_FOCUS_COUNT) {
        if (ppcBody) *ppcBody = "";
        return 0U;
    }
    size_t xLen = xBpeDecodeNul(&k_au8FocusHelpBlob[k_au16FocusCardOff[u8CardIdx]], pcBuf, xBufCap);
    char *pTab = pcBuf;
    while (*pTab && *pTab != '\t') pTab++;
    if (*pTab == '\t') {
        *pTab = '\0';
        if (ppcBody) *ppcBody = pTab + 1;
    } else {
        if (ppcBody) *ppcBody = "";
    }
    return xLen;
}
