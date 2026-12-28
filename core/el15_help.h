// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_help.h — 9-category XIP SCPI command & syntax reference (matches ate-atorch-t3-open)
#ifndef EL15_HELP_H
#define EL15_HELP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15HELP_TOPIC_COUNT 9U

typedef enum {
    el15HSTY_HEAD = 0, // Section heading (amber)
    el15HSTY_CODE = 1, // SCPI command / syntax line (cyan)
    el15HSTY_BODY = 2, // Descriptive note / parameters (white)
} el15_help_style_e;

typedef struct {
    uint8_t     u8Style; // el15_help_style_e
    uint8_t     u8Sec;   // 0=always, 1=only when SYST:DIAG ON, 2=only when SYST:DIAG OFF
    const char *pcText;  // <= 40 chars (fits 304 px proportional Md10x16 with zero wrapping)
} el15_help_line_t;

typedef struct {
    const char             *pcId;
    const char             *pcTitle;
    const char             *pcSub;
    const el15_help_line_t *psLines;
    uint8_t                 u8LineCount;
} el15_help_topic_t;

uint8_t                  u8El15HelpTopicCount(void);
const el15_help_topic_t *psEl15HelpTopic(uint8_t u8Idx);
int                      iEl15HelpFindTopic(const char *pcIdOrTitle);
uint8_t                  u8El15HelpVisibleCount(uint8_t u8TopicIdx, bool bDiagUnlocked);
const char              *pcEl15HelpVisibleLine(uint8_t u8TopicIdx, bool bDiagUnlocked,
                                               uint8_t u8VisIdx, uint8_t *pu8Style);

#ifdef __cplusplus
}
#endif

#endif // EL15_HELP_H
