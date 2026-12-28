// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_help.c — 9-category Flash-resident SCPI command & syntax reference (0 B SRAM)
// Note: Avoid '|' inside text strings so SYST:HELP? keeps '|' strictly as line delimiter.
#include "el15_help.h"

#include <stddef.h>

// Byte 0 of each NUL-terminated packed line encodes style + DIAG visibility:
// 'H'=HEAD/all, 'C'=CODE/all, 'B'=BODY/all, '1'=HEAD/diagON, '2'=CODE/diagON, '3'=HEAD/diagOFF, '4'=BODY/diagOFF
#define H(s)     "H" s "\0"
#define C(s)     "C" s "\0"
#define B(s)     "B" s "\0"
#define H_ON(s)  "1" s "\0"
#define C_ON(s)  "2" s "\0"
#define H_OFF(s) "3" s "\0"
#define B_OFF(s) "4" s "\0"

static const char kIeee[] =
    H("IEEE 488.2 & STATUS")
    C("*IDN?")
    B("  ALIENTEK,EL15-OPEN,<ser>,<ver>")
    C("*RST  /  *CLS")
    B("  Reset state / Clear err & regs")
    C("*ESE <0..255> / ?   *ESR?")
    C("*SRE <0..255> / ?   *STB?")
    C("*OPC  *OPC?  *TST?  *WAI")
    C("*SAV <0..9>  *RCL <0..9>")
    B("  CRC32 state slots (MEM:NST? -> 10)")
    C("STAT:OPER[:EVEN]? / COND? / ENAB")
    C("STAT:QUES[:EVEN]? / COND? / ENAB")
    C("STAT:PRES")
    B("  Zero OPER and QUES enable regs");

static const char kLoad[] =
    H("LOAD CONTROL & MODES")
    C("INP[:STAT] ON/OFF/1/0  /  INP?")
    B("  OUTP[:STAT] alias; blocked on fault")
    C("FUNC CURR/VOLT/RES/POW  /  FUNC?")
    C("FUNC:MODE FIX/BATT/DCR  /  ?")
    C("CURR <0..12A/MIN/MAX/DEF>  /  ?")
    C("VOLT <0.1..60V/MIN/MAX/DEF> / ?")
    C("RES <0.1..7500/MIN/MAX/DEF> / ?")
    C("POW <0..150W/MIN/MAX/DEF>  /  ?")
    C("BATT:LEV <0..12A>  /  ?")
    B("  Battery constant discharge current")
    C("BATT:CUT <0.1..60V>  /  ?")
    B("  Auto-stop cutoff voltage")
    C("DCR:I1 / DCR:I2 <0.05..12A> / ?")
    B("  DCR 2-step pulse currents");

static const char kProt[] =
    H("PROTECTION LIMITS (P1)")
    C("VOLT:PROT <0.5..62V>  /  ?")
    B("  Over-Voltage trip (5-20% > CV/DUT)")
    C("CURR:PROT <0.1..12.5A>  /  ?")
    B("  Over-Current trip (10-20% > CC)")
    C("POW:PROT <0.5..153W>  /  ?")
    B("  Over-Power trip (150W MOSFET max)")
    C("SYST:TEMP:PROT <50..90C>  /  ?")
    B("  Heatsink NTC over-temp trip")
    C("VOLT:OFF <0..60V>  /  ?")
    B("  Under-Voltage cutoff (0 = OFF)")
    C("INP:PROT:CLE  /  INP:PROT:TRIP?")
    C("VOLT/CURR/POW:PROT:TRIP?")
    C("SYST:TEMP:PROT:TRIP?");

static const char kMeas[] =
    H("MEASURE & FETCH")
    C("MEAS:VOLT?  /  MEAS:CURR?")
    B("  Live calibrated V (V) and I (A)")
    C("MEAS:POW?   /  MEAS:RES?")
    B("  Power (W) and load resistance (ohm)")
    C("MEAS:AHO?   /  MEAS:WHO?")
    B("  Integrated Ah and Wh counters")
    C("MEAS:ETIM?  /  MEAS:DCR?")
    B("  Elapsed load time (s) & DCR (ohm)")
    C("FETC:VOLT/CURR/POW/RES?")
    C("FETC:AHO/WHO/ETIM/DCR?")
    B("  Cached readouts (same units)")
    C("SYST:MEAS:TEMP?  /  SYST:FAN:SPE?")
    B("  Heatsink temp (C) & fan step 0..5");

static const char kProf[] =
    H("NVS TEST PROFILES (P0..P7)")
    C("PROF:LIST?")
    B("  List all valid saved slots & names")
    C("PROF:ACT?")
    B("  Active/last-used slot & name")
    C("PROF:LOAD <0..7>")
    B("  Load slot (forces Load OFF first)")
    C("PROF:SAV <0..7>[,\"<name>\"]")
    B("  Save current cfg to LittleFS slot")
    C("PROF:DEL <1..7>")
    B("  Delete user profile (P0 protected)")
    B("UI: MENU > PROFILES > EDIT edits all")
    B("fields directly with auto-save.");

static const char kDisp[] =
    H("DISPLAY & GRAPHS")
    C("DISP:BRIG <1..10>  /  ?")
    B("  Active LCD backlight (19-100% PWM)")
    C("DISP:DIM:LEV <0..10>  /  ?")
    B("  Dimmed backlight level (0 = OFF)")
    C("DISP:SAV:TIM <0..7200s>  /  ?")
    B("  Screen saver timeout (0 = never)")
    C("DISP:STAT?")
    B("  Returns ACTIVE/DIM/SLEEP,<duty%>")
    C("DISP:PLOT:WIND <5/15/30/60/300>")
    B("  Non-clearing plot interval (s)")
    B("Hold Home 1s for immediate LCD sleep.");

static const char kSyst[] =
    H("SYSTEM, BT & OTA")
    C("SYST:ERR?  /  SYST:ERR:COUN?")
    C("SYST:VERS?")
    B("  Returns 1999.0 (SCPI-99)")
    C("SYST:REM / RWL / LOC")
    B("  Lock / unlock front-panel keypad")
    C("SYST:BOOT:MODE <MAIN/CC/CV/..>")
    C("SYST:COMM:BLE:ENAB ON/OFF / ?")
    C("SYST:COMM:BLE:NAME \"<name>\" / ?")
    C("SYST:COMM:BT:FAIL ON/OFF / ?")
    C("SYST:LOCK:REQ? / REL / OWN?")
    C("SYST:FAN:PWM <-1/0..100> / ?")
    B("  -1 = AUTO, 0..100% (USB+DIAG)")
    C("SYST:HELP:TOP?  /  SYST:HELP?")
    C("SYST:HELP:HEAD? / SYNT? / JSON?")
    C("SYST:DIAG ON/OFF / ?");

static const char kLog[] =
    H("SENSE & LITTLEFS LOGS")
    C("VOLT:SENS INT/EXT  /  ?")
    B("  INT = 2-Wire banana, EXT = 4W XT30")
    C("SENS:SAMP:RATE <40..2000>  /  ?")
    B("  24-bit ADC SPS (40/90/180/350/660/")
    B("  1200/2000). Default 1200 SPS.")
    C("DATA:LOG:COUN?")
    B("  Returns <session_rec>,<event_rec>")
    C("DATA:LOG:EVEN? [i] / SESS? [i]")
    C("DATA:LOG:CLE")
    B("  Clears /log/session.bin & events.bin")
    B("LittleFS partition: 304 KiB NZW")
    B("0x08062000..0x080ADFFF (BL safe).");

static const char kSyn[] =
    H("SCPI SYNTAX & ERRORS")
    B("End lines LF/CR; max 512 B; ; sep.")
    B("MIN/MAX/DEF accepted on setpoints.")
    C("-102 Syntax    -104 Data type")
    C("-109 Missing   -113 Bad header")
    C("-200 Exec err  -221 Conflict/Lock")
    C("-222 Range     -223 Too much data")
    C("-224 Bad val   -363 Input overrun")
    H_ON("DIAG UNLOCKED (USB ONLY, 5m TMO)")
    C_ON("DIAG:HW?  /  DIAG:CAL?")
    C_ON("DIAG:KEY <0..8/10..18>  DIAG:FAUL")
    C_ON("SYST:OTA:BEG <sz>,\"<crc32>\"")
    C_ON("SYST:OTA:DATA \"<hex>\" / POS?")
    C_ON("SYST:OTA:VER? / STAT? / COMM / ABOR")
    C_ON("SYST:DFU  (Hold Gear on reboot)")
    H_OFF("DIAG LOCKED (SYST:DIAG OFF)")
    B_OFF("Send SYST:DIAG ON over USB.");

static const el15_help_topic_t kTopics[el15HELP_TOPIC_COUNT] = {
    { "ieee", "IEEE / *",  "*IDN *RST",     kIeee, 14U },
    { "load", "LOAD/MODE", "INP CC/CV",     kLoad, 15U },
    { "prot", "PROTECT",   "OVP OCP OPP",   kProt, 14U },
    { "meas", "MEASURE",   "MEAS FETCh",    kMeas, 14U },
    { "prof", "PROFILES",  "P0..P7 NVS",    kProf, 13U },
    { "disp", "DISPLAY",   "BL Saver",      kDisp, 12U },
    { "syst", "SYSTEM",    "BLE Fan",       kSyst, 16U },
    { "log",  "LOG/SENS",  "4W SPS Logs",   kLog,  13U },
    { "syn",  "SYNTAX",    "Err & DIAG",    kSyn,  17U },
};

static bool bTagVisible(char cTag, bool bDiagUnlocked, uint8_t *pu8Style)
{
    uint8_t u8Sty = el15HSTY_BODY;
    uint8_t u8Sec = 0U;
    switch (cTag) {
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
    const char *p = t->pcPacked;
    uint8_t u8Cnt = 0U;
    for (uint8_t i = 0U; i < t->u8LineCount; i++) {
        if (bTagVisible(*p, bDiagUnlocked, NULL)) u8Cnt++;
        while (*p) p++;
        p++;
    }
    return u8Cnt;
}

const char *pcEl15HelpVisibleLine(uint8_t u8TopicIdx, bool bDiagUnlocked,
                                  uint8_t u8VisIdx, uint8_t *pu8Style)
{
    if (u8TopicIdx >= el15HELP_TOPIC_COUNT) return NULL;
    const el15_help_topic_t *t = &kTopics[u8TopicIdx];
    const char *p = t->pcPacked;
    uint8_t u8Seen = 0U;
    for (uint8_t i = 0U; i < t->u8LineCount; i++) {
        uint8_t u8Sty = el15HSTY_BODY;
        if (bTagVisible(*p, bDiagUnlocked, &u8Sty)) {
            if (u8Seen == u8VisIdx) {
                if (pu8Style) *pu8Style = u8Sty;
                return p + 1;
            }
            u8Seen++;
        }
        while (*p) p++;
        p++;
    }
    return NULL;
}
