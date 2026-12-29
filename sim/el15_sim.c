// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_sim.c — Host-native EL15 SCPI simulator (TCP raw socket, default port 5025)
// Simulates physical load response + CC/CV/CR/CP + battery discharge + faults.
#include "el15_cal.h"
#include "el15_config.h"
#include "el15_ctrl.h"
#include "el15_scpi.h"
#include "el15_tran.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static el15_ctrl_t       g_sCtrl;
static el15_prof_store_t g_sProf;
static el15_disp_pwr_t   g_sDisp;
static el15_hist_t       g_sHist;
static el15_hist_t       g_sHistFreeze;
static el15_storage_t    g_sStorage;
static el15_ota_t        g_sOta;
static el15_cal_t        g_sCal;
static el15_tran_rt_t    g_sTranRt;
static uint8_t           g_au8NorMem[64U * 2048U];
static int               g_iClientFd = -1;

static int xSimNorRd(uint32_t u32Blk, uint32_t u32Off, void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    (void)pvCtx;
    memcpy(pvBuf, &g_au8NorMem[u32Blk * 2048U + u32Off], u32Len);
    return 0;
}

static int xSimNorWr(uint32_t u32Blk, uint32_t u32Off, const void *pvBuf, uint32_t u32Len, void *pvCtx)
{
    (void)pvCtx;
    const uint8_t *pu8Src = (const uint8_t *)pvBuf;
    uint8_t *pu8Dst = &g_au8NorMem[u32Blk * 2048U + u32Off];
    for (uint32_t u32I = 0U; u32I < u32Len; u32I++) pu8Dst[u32I] &= pu8Src[u32I];
    return 0;
}

static int xSimNorEr(uint32_t u32Blk, void *pvCtx)
{
    (void)pvCtx;
    memset(&g_au8NorMem[u32Blk * 2048U], 0xFF, 2048U);
    return 0;
}

static void vSimGateOff(void)
{
    vEl15TranDisarm(&g_sTranRt, &g_sCtrl);
    g_sCtrl.bLoadOn = false;
}

static bool bSimTranTrig(void *pvUd)
{
    (void)pvUd;
    if (!g_sTranRt.bArmed || bEl15TranConfigChanged(&g_sTranRt, &g_sCtrl)) {
        if (!bEl15TranArm(&g_sTranRt, &g_sCtrl, &g_sCal, NULL, NULL)) {
            return false;
        }
    }
    return bEl15TranTrigger(&g_sTranRt, &g_sCtrl, NULL, NULL);
}

static int xSimWrite(const void *pvData, int iLen, void *pvUd)
{
    (void)pvUd;
    if (g_iClientFd < 0 || iLen <= 0) {
        return 0;
    }
    return (int)send(g_iClientFd, pvData, (size_t)iLen, 0);
}

static void vSimStepPhysics(float fSrc_V, float fDt_s)
{
    float fVolt_V = fSrc_V;
    float fCurr_A = 0.0f;
    if (g_sCtrl.bLoadOn) {
        if (g_sCtrl.eOpMode == EL15_OPMODE_TRAN) {
            if (!g_sTranRt.bArmed || bEl15TranConfigChanged(&g_sTranRt, &g_sCtrl)) {
                (void)bEl15TranArm(&g_sTranRt, &g_sCtrl, &g_sCal, NULL, NULL);
            }
            fCurr_A = (g_sCtrl.sTran.u8ActiveLvl == (uint8_t)EL15_TRAN_LVL_B)
                          ? g_sCtrl.sTran.fLevelB_A : g_sCtrl.sTran.fLevelA_A;
        } else if (g_sCtrl.eOpMode == EL15_OPMODE_LIST && g_sCtrl.sList.bRunning) {
            const el15_list_step_t *psS = &g_sCtrl.sList.asSteps[g_sCtrl.sList.u8ActiveStep];
            switch (psS->eFunc) {
            case EL15_FUNC_CURR: fCurr_A = psS->fLevel; break;
            case EL15_FUNC_VOLT: fCurr_A = (fVolt_V > psS->fLevel) ? (fVolt_V - psS->fLevel) * 2.0f : 0.0f; break;
            case EL15_FUNC_RES:  fCurr_A = (psS->fLevel > 0.01f) ? fVolt_V / psS->fLevel : 0.0f; break;
            case EL15_FUNC_POW:  fCurr_A = (fVolt_V > 0.05f) ? psS->fLevel / fVolt_V : 0.0f; break;
            }
        } else {
            switch (g_sCtrl.eFunc) {
            case EL15_FUNC_CURR: fCurr_A = g_sCtrl.fCurr_A; break;
            case EL15_FUNC_VOLT: fCurr_A = (fVolt_V > g_sCtrl.fVolt_V) ? (fVolt_V - g_sCtrl.fVolt_V) * 2.0f : 0.0f; break;
            case EL15_FUNC_RES:  fCurr_A = (g_sCtrl.fRes_Ohm > 0.01f) ? fVolt_V / g_sCtrl.fRes_Ohm : 0.0f; break;
            case EL15_FUNC_POW:  fCurr_A = (fVolt_V > 0.05f) ? g_sCtrl.fPow_W / fVolt_V : 0.0f; break;
            }
        }
        if (fCurr_A > 12.5f) fCurr_A = 12.5f;
    }
    float fTemp_degC = 28.0f + (fVolt_V * fCurr_A) * 0.35f;
    u16El15CtrlUpdateMeas(&g_sCtrl, fVolt_V, fCurr_A, fTemp_degC, fDt_s, 0U);
    vEl15HistPush(&g_sHist, (int32_t)(fVolt_V * 10000.0f), (int32_t)(fCurr_A * 10000.0f));
}

int main(int iArgc, char **ppcArgv)
{
    int iPort = 5025;
    if (iArgc > 1) {
        iPort = atoi(ppcArgv[1]);
    }

    vEl15CtrlInit(&g_sCtrl, vSimGateOff);
    vEl15CalInitDefaults(&g_sCal);
    vEl15ProfInit(&g_sProf);
    vEl15DispPwrInit(&g_sDisp, 0U);
    vEl15HistInit(&g_sHist);
    memset(g_au8NorMem, 0xFF, sizeof(g_au8NorMem));
    el15_blkdev_t sSimDev = { xSimNorRd, xSimNorWr, xSimNorEr, NULL, 2048U, 64U };
    (void)xEl15StorageMount(&g_sStorage, &sSimDev, true);
    vEl15OtaInit(&g_sOta, &g_sStorage);
    xEl15ScpiInit(&g_sCtrl, "ALIENTEK,EL15-OPEN,SIM0001," EL15_FW_VERSION "-HW2.0");
    vEl15ScpiBindEnv(&g_sProf, &g_sDisp, &g_sHist);
    vEl15ScpiBindTraceFreeze(&g_sHistFreeze, NULL);
    vEl15ScpiBindStorage(&g_sStorage, &g_sOta);
    vEl15ScpiBindTranTrigCb(bSimTranTrig, NULL);
    vSimStepPhysics(12.0f, 0.0f);

    int iSrv = socket(AF_INET, SOCK_STREAM, 0);
    if (iSrv < 0) {
        perror("socket");
        return 1;
    }
    int iOpt = 1;
    setsockopt(iSrv, SOL_SOCKET, SO_REUSEADDR, &iOpt, sizeof(iOpt));

    struct sockaddr_in sAddr;
    memset(&sAddr, 0, sizeof(sAddr));
    sAddr.sin_family      = AF_INET;
    sAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sAddr.sin_port        = htons((uint16_t)iPort);

    if (bind(iSrv, (struct sockaddr *)&sAddr, sizeof(sAddr)) != 0 || listen(iSrv, 1) != 0) {
        perror("bind/listen");
        close(iSrv);
        return 1;
    }
    fprintf(stderr, "[el15-sim] Listening on 127.0.0.1:%d (SCPI-RAW)\n", iPort);

    for (;;) {
        int iFd = accept(iSrv, NULL, NULL);
        if (iFd < 0) {
            break;
        }
        g_iClientFd = iFd;
        setsockopt(iFd, IPPROTO_TCP, TCP_NODELAY, &iOpt, sizeof(iOpt));

        scpi_asm_t sAsm;
        vScpiAsmInit(&sAsm);
        scpi_t sCtx;
        memset(&sCtx, 0, sizeof(sCtx));
        sCtx.pfWrite = xSimWrite;
        sCtx.Chan    = 0;

        uint8_t au8Buf[256];
        for (;;) {
            ssize_t xGot = recv(iFd, au8Buf, sizeof(au8Buf), 0);
            if (xGot <= 0) {
                break;
            }
            for (ssize_t xK = 0; xK < xGot; xK++) {
                int iRv = xScpiAsmFeed(&sAsm, au8Buf[xK]);
                if (iRv == scpiASM_LINE) {
                    vSimStepPhysics(12.0f, 0.1f);
                    vScpiExec(&sCtx, sAsm.acBuf);
                    vSimStepPhysics(12.0f, 0.0f);
                } else if (iRv == scpiASM_REJECT) {
                    vScpiError(&sCtx, sAsm.Err, NULL);
                }
            }
        }
        close(iFd);
        g_iClientFd = -1;
    }

    close(iSrv);
    return 0;
}
