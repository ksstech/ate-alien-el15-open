// SPDX-License-Identifier: MIT
// scpi_ieee.c - Copyright (c) 2026 - André M Maree / KSS Technologies (Pty) Ltd. See include/scpi.h.
//
// The IEEE 488.2 common commands and the SCPI-99 required SYSTem and STATus rows, the same for every instrument.
// xScpiStart adds this table first. A project sets the device part through the scpi_cfg_t hooks (pfRst, pfCls, pfTst,
// pfIdle, pfOper, pfQues), not with rows of its own.
//
// Origin: ate-esp-testbed jig/main/scpi_cmds.c 0.5.1.136 (s_core rows). Differences from the testbed are marked "Testbed:".
// Not here (instrument-specific in the testbed): *TRG, ABORt, SYSTem:LOCK, SYSTem:MODE.

#include <stddef.h>
#include "scpi.h"

#define NUM_OF(a)	(sizeof(a) / sizeof((a)[0]))

static int xIdle(const scpi_t * x) {						// 0 = idle
	const scpi_cfg_t * c = psScpiCfg();
	return c->pfIdle ? c->pfIdle(x->bNoWait ? 0 : scpiOPC_MS) : 0;
}

static int fnIdn(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	const char * p = psScpiCfg()->pcIdn;
	vScpiReply(x, "%s", p ? p : "");
	return 0;
}

// *RST: the device part only. IEEE 488.2 10.32: the error queue, ESR, ESE, SRE and the STATus enables are not changed.
// Testbed: also cleared the error queue and ESR.
static int fnRst(scpi_t * x, const scpi_val_t * v, int n) {
	(void) x; (void) v; (void) n;
	if (psScpiCfg()->pfRst) psScpiCfg()->pfRst();
	return 0;
}

// *CLS: this channel's error queue, ESR and OPER / QUES event registers, then the device's sticky flags. ESE and SRE stay
// (IEEE 488.2 10.3).
static int fnCls(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	vScpiErrClear(x->Chan);
	(void) u8ScpiEsr(x->Chan, true);
	vScpiStatClear(x->Chan);
	if (psScpiCfg()->pfCls) psScpiCfg()->pfCls();
	return 0;
}

// *OPC: ESR bit 0 when the device is idle (after a wait of up to scpiOPC_MS). Not idle in time: the bit stays clear.
// Testbed: set the bit after the wait in every case.
static int fnOpc(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	if (xIdle(x) == 0) vScpiEsrOr(x->Chan, scpiESR_OPC);
	return 0;
}

// *OPC?: "1" when idle; "0" when not idle in time (the reply line is never held for ever; testbed rule).
static int fnOpcQ(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	vScpiReply(x, "%d", xIdle(x) == 0);
	return 0;
}

static int fnWai(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; (void) xIdle(x); return 0; }
static int fnEsrQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u8ScpiEsr(x->Chan, true)); return 0; }
static int fnEse(scpi_t * x, const scpi_val_t * v, int n) { (void) n; vScpiEseSet(x->Chan, (uint8_t) v[0].i); return 0; }
static int fnEseQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u8ScpiEse(x->Chan)); return 0; }
static int fnSre(scpi_t * x, const scpi_val_t * v, int n) { (void) n; vScpiSreSet(x->Chan, (uint8_t) v[0].i); return 0; }
static int fnSreQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u8ScpiSre(x->Chan)); return 0; }
static int fnStbQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u8ScpiStb(x->Chan)); return 0; }

// *TST?: pfTst, 0 = pass. Testbed: 1 when any QUES condition bit was set.
static int fnTstQ(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	vScpiReply(x, "%d", psScpiCfg()->pfTst ? psScpiCfg()->pfTst() : 0);
	return 0;
}

static int fnErrQ(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	int Code;
	char Msg[scpiERR_MSG];
	xScpiErrPop(x->Chan, &Code, Msg, sizeof(Msg));
	vScpiReply(x, "%d,\"%s\"", Code, Msg);
	return 0;
}

static int fnErrCntQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%d", xScpiErrCount(x->Chan)); return 0; }
static int fnVersQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "1999.0"); return 0; }
static int fnHelpQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; (void) xScpiHelpStream(x); return 0; }	// no transport: no reply is read

static unsigned uCond(uint32_t (*pf)(void)) { return pf ? (unsigned) (pf() & 0x7FFF) : 0; }
static int fnOperQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u16ScpiOperEvt(x->Chan, true)); return 0; }
static int fnOperCondQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", uCond(psScpiCfg()->pfOper)); return 0; }
static int fnOperEna(scpi_t * x, const scpi_val_t * v, int n) { (void) n; vScpiOperEnaSet(x->Chan, (uint16_t) (v[0].i & 0x7FFF)); return 0; }
static int fnOperEnaQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u16ScpiOperEna(x->Chan)); return 0; }
static int fnQuesQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u16ScpiQuesEvt(x->Chan, true)); return 0; }
static int fnQuesCondQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", uCond(psScpiCfg()->pfQues)); return 0; }
static int fnQuesEna(scpi_t * x, const scpi_val_t * v, int n) { (void) n; vScpiQuesEnaSet(x->Chan, (uint16_t) (v[0].i & 0x7FFF)); return 0; }
static int fnQuesEnaQ(scpi_t * x, const scpi_val_t * v, int n) { (void) v; (void) n; vScpiReply(x, "%u", (unsigned) u16ScpiQuesEna(x->Chan)); return 0; }

// STATus:PRESet: the OPER and QUES enable registers to 0 (SCPI-99 20.7). Testbed: set ESE = 255 and SRE = 0 instead.
static int fnPres(scpi_t * x, const scpi_val_t * v, int n) {
	(void) v; (void) n;
	vScpiOperEnaSet(x->Chan, 0);
	vScpiQuesEnaSet(x->Chan, 0);
	return 0;
}

static const scpi_par_t pByte[] = { { "value", scpiT_INT, 0, NULL, 0, 255, 0, NULL } };
static const scpi_par_t pWord[] = { { "value", scpiT_INT, 0, NULL, 0, 65535, 0, NULL } };	// bit 15 is dropped (never used)

static const scpi_cmd_t asIeee[] = {
	{ "*IDN", NULL, NULL, NULL, fnIdn, "identity: maker,model,serial,firmware", scpiCF_LOCAL_OK, 0, 0 },
	{ "*RST", NULL, fnRst, NULL, NULL, "reset the device to its reset state", 0, 0, 0 },
	{ "*CLS", NULL, fnCls, NULL, NULL, "clear the error queue and the event registers of this channel", 0, 0, 0 },
	{ "*OPC", NULL, fnOpc, NULL, fnOpcQ, "operation complete: ESR bit 0 / 1 when idle", 0, 0, 0 },
	{ "*WAI", NULL, fnWai, NULL, NULL, "wait until idle", 0, 0, 0 },
	{ "*ESR", NULL, NULL, NULL, fnEsrQ, "standard event status register, read and clear", 0, 0, 0 },
	{ "*ESE", pByte, fnEse, NULL, fnEseQ, "standard event status enable 0..255", 0, 1, 0 },
	{ "*SRE", pByte, fnSre, NULL, fnSreQ, "service request enable 0..255 (bit 6 ignored)", 0, 1, 0 },
	{ "*STB", NULL, NULL, NULL, fnStbQ, "status byte", 0, 0, 0 },
	{ "*TST", NULL, NULL, NULL, fnTstQ, "self-test: 0 = pass", 0, 0, 0 },
	{ "SYSTem:ERRor[:NEXT]", NULL, NULL, NULL, fnErrQ, "next error: code and text", scpiCF_LOCAL_OK, 0, 0 },	// no '"' in help (xScpiDumpJson)
	{ "SYSTem:ERRor:COUNt", NULL, NULL, NULL, fnErrCntQ, "errors in the queue", scpiCF_LOCAL_OK, 0, 0 },
	{ "SYSTem:VERSion", NULL, NULL, NULL, fnVersQ, "SCPI version", 0, 0, 0 },
	{ "SYSTem:HELP:HEADers", NULL, NULL, NULL, fnHelpQ, "all headers, one line", 0, 0, 0 },
	{ "STATus:OPERation[:EVENt]", NULL, NULL, NULL, fnOperQ, "operation event register, read and clear", 0, 0, 0 },
	{ "STATus:OPERation:CONDition", NULL, NULL, NULL, fnOperCondQ, "operation condition register", 0, 0, 0 },
	{ "STATus:OPERation:ENABle", pWord, fnOperEna, NULL, fnOperEnaQ, "operation enable register", 0, 1, 0 },
	{ "STATus:QUEStionable[:EVENt]", NULL, NULL, NULL, fnQuesQ, "questionable event register, read and clear", 0, 0, 0 },
	{ "STATus:QUEStionable:CONDition", NULL, NULL, NULL, fnQuesCondQ, "questionable condition register", 0, 0, 0 },
	{ "STATus:QUEStionable:ENABle", pWord, fnQuesEna, NULL, fnQuesEnaQ, "questionable enable register", 0, 1, 0 },
	{ "STATus:PRESet", NULL, fnPres, NULL, NULL, "OPER and QUES enable registers to 0", 0, 0, 0 },
};

const scpi_table_t sScpiIeee = { "IEEE", asIeee, NUM_OF(asIeee) };
