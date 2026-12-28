// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_help.h — 9-category BPE-compressed SCPI & Focus Help reference (0 B SRAM, 0 B heap)
#ifndef EL15_HELP_H
#define EL15_HELP_H

#include "el15_help_data.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15HELP_TOPIC_COUNT      9U
#define el15HELP_LINE_BUF_SZ      64U  // Verified > el15HELP_MAX_LINE_LEN via _Static_assert
#define el15HELP_CARD_BUF_SZ      224U // Verified > el15HELP_MAX_CARD_LEN via _Static_assert
#define el15HELP_BODY_LINE_BUF_SZ 44U  // Verified > el15HELP_MAX_BODY_LINE_LEN via _Static_assert

typedef enum {
    el15HSTY_HEAD = 0, // Section heading (amber)
    el15HSTY_CODE = 1, // SCPI command / syntax line (cyan)
    el15HSTY_BODY = 2, // Descriptive note / parameters (white)
} el15_help_style_e;

typedef struct {
    const char *pcId;
    const char *pcTitle;
    const char *pcSub;
    uint16_t    u16BlobOff;
    uint8_t     u8LineCount;
} el15_help_topic_t;

uint8_t                  u8El15HelpTopicCount(void);
const el15_help_topic_t *psEl15HelpTopic(uint8_t u8Idx);
int                      iEl15HelpFindTopic(const char *pcIdOrTitle);
uint8_t                  u8El15HelpVisibleCount(uint8_t u8TopicIdx, bool bDiagUnlocked);

// Zero-SRAM BPE line decoder into caller's stack buffer (returns decoded length, 0 if invalid)
size_t xEl15HelpVisibleLine(uint8_t u8TopicIdx, bool bDiagUnlocked, uint8_t u8VisIdx,
                            uint8_t *pu8Style, char *pcOut, size_t xOutCap);

// Zero-SRAM BPE focus/global help card decoder ("Title\tBody" into pcBuf; sets *ppcBody past '\t')
uint8_t u8El15HelpFocusCardCount(void);
size_t  xEl15HelpFocusCard(uint8_t u8CardIdx, char *pcBuf, size_t xBufCap, const char **ppcBody);

#ifdef __cplusplus
}
#endif

#endif // EL15_HELP_H
