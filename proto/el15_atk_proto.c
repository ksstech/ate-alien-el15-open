// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_atk_proto.c — Optional compile-gated Alientek atk-xtool BT protocol compatibility
#include "el15_atk_proto.h"
#include "el15_scpi.h"

#if EL15_ENABLE_ATK_PROTO

#include <math.h>
#include <string.h>

uint8_t u8El15AtkChecksum(const uint8_t *pu8Buf, uint32_t u32Len)
{
    uint8_t u8Sum = 0U;
    for (uint32_t i = 0U; i < u32Len; i++) {
        u8Sum = (uint8_t)(u8Sum + pu8Buf[i]);
    }
    return (uint8_t)(0U - u8Sum);
}

static void vPutU16Le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8);
}

static void vPutI32Le(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)(u & 0xFFU);
    p[1] = (uint8_t)((u >> 8) & 0xFFU);
    p[2] = (uint8_t)((u >> 16) & 0xFFU);
    p[3] = (uint8_t)((u >> 24) & 0xFFU);
}

static void vPutF32Le(uint8_t *p, float f)
{
    uint32_t u = 0U;
    memcpy(&u, &f, 4U);
    vPutI32Le(p, (int32_t)u);
}

static float fGetF32Le(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0]
               | ((uint32_t)p[1] << 8)
               | ((uint32_t)p[2] << 16)
               | ((uint32_t)p[3] << 24);
    float f = 0.0f;
    memcpy(&f, &u, 4U);
    return f;
}

static void vSendRspDev(el15_atk_proto_t *psAtk, uint16_t u16DevId, uint8_t u8Func, const uint8_t *pu8Data, uint8_t u8Len)
{
    if (!psAtk || !psAtk->pfWrite || u8Len > 32U) return;
    uint8_t au8Tx[5U + 32U + 1U];
    au8Tx[0] = el15ATK_MAGIC_RSP;
    au8Tx[1] = (uint8_t)(u16DevId & 0xFFU);
    au8Tx[2] = (uint8_t)(u16DevId >> 8);
    au8Tx[3] = u8Func;
    au8Tx[4] = u8Len;
    if (u8Len > 0U && pu8Data) {
        memcpy(&au8Tx[5], pu8Data, u8Len);
    }
    au8Tx[5U + u8Len] = u8El15AtkChecksum(au8Tx, (uint32_t)(5U + u8Len));
    (void)psAtk->pfWrite(au8Tx, (int)(6U + u8Len), psAtk->pvUd);
}

static void vSendRsp(el15_atk_proto_t *psAtk, uint8_t u8Func, const uint8_t *pu8Data, uint8_t u8Len)
{
    vSendRspDev(psAtk, el15ATK_DEV_ID, u8Func, pu8Data, u8Len);
}

static uint8_t u8MapAlarmCode(uint16_t u16Latched)
{
    if (u16Latched & EL15_FLT_OVP)    return 1U;
    if (u16Latched & EL15_FLT_OCP)    return 2U;
    if (u16Latched & EL15_FLT_OPP)    return 3U;
    if (u16Latched & EL15_FLT_OTP)    return 4U;
    if (u16Latched & EL15_FLT_NTC)    return 5U;
    if (u16Latched & EL15_FLT_REV)    return 6U;
    if (u16Latched & EL15_FLT_EXT_IC) return 7U;
    if (u16Latched & EL15_FLT_LEAK)   return 8U;
    if (u16Latched & EL15_FLT_UVP)    return 9U;
    if (u16Latched & EL15_FLT_SUP_UV) return 10U;
    return 0U;
}

static bool bValidBleNameChar(uint8_t ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

static uint16_t u16BuildStateWord(const el15_ctrl_t *psC)
{
    uint16_t u16Meas = 1U; // Basic
    uint16_t u16Work = (uint16_t)psC->eFunc; // 0=CC, 1=CV, 2=CR, 3=CP
    if (psC->eOpMode == EL15_OPMODE_BATT) {
        u16Meas = 2U; u16Work = 0U;
    } else if (psC->eOpMode == EL15_OPMODE_DCR) {
        u16Meas = 2U; u16Work = 1U;
    }
    uint16_t u16Fan = (psC->sMeas.u8FanSpeed > 5U) ? 5U : (uint16_t)psC->sMeas.u8FanSpeed;
    uint16_t u16Alm = (uint16_t)u8MapAlarmCode(psC->sSafety.u16LatchedFaults);
    uint16_t u16St  = (uint16_t)((u16Meas & 7U)
                    | ((u16Work & 7U) << 3)
                    | ((u16Fan & 7U) << 6)
                    | (psC->bLoadOn ? (1U << 9) : 0U)
                    | (psC->bPanelLocked ? (1U << 10) : 0U)
                    | ((u16Alm & 0xFU) << 12));
    return u16St;
}

static void vHandleFrame(el15_atk_proto_t *psAtk)
{
    el15_ctrl_t *psC = psAtk->psCtrl;
    uint16_t u16DevId = (uint16_t)psAtk->au8Rx[1] | ((uint16_t)psAtk->au8Rx[2] << 8);
    uint8_t  u8Func   = psAtk->au8Rx[3];
    uint8_t  u8Len    = psAtk->au8Rx[4];
    const uint8_t *pu8Dat = &psAtk->au8Rx[5];

    if (u16DevId != el15ATK_DEV_ID && !(u8Func == 0x00U && u16DevId == el15ATK_DEV_BCAST)) {
        psAtk->u32FramesErr++;
        return;
    }
    psAtk->u32FramesOk++;

    switch (u8Func) {
    case 0x00U: { // Identify -> echo request dev_id (0xFFFF on broadcast) + payload 0x0307 (verified HW V1.8)
        uint8_t au8Id[2] = { (uint8_t)(el15ATK_DEV_ID & 0xFFU), (uint8_t)(el15ATK_DEV_ID >> 8) };
        vSendRspDev(psAtk, u16DevId, 0x00U, au8Id, 2U);
        break;
    }
    case 0x02U: { // Versions -> { boot, app, hw } (x10)
        uint8_t au8Ver[3] = { 0U, psAtk->u8AppVer_x10, psAtk->u8HwVer_x10 };
        vSendRsp(psAtk, 0x02U, au8Ver, 3U);
        break;
    }
    case 0x03U: { // Mode: (work << 3) | meas -> CC 01, CV 09, CR 11, CP 19, CAP 02, DCR 0A
        if (u8Len != 1U || !bEl15ScpiLockAllowsChan(1U)) return;
        uint8_t u8M = pu8Dat[0];
        el15_func_e   eFunc = psC->eFunc;
        el15_opmode_e eOp   = psC->eOpMode;
        if      (u8M == 0x01U) { eOp = EL15_OPMODE_FIXED; eFunc = EL15_FUNC_CURR; }
        else if (u8M == 0x09U) { eOp = EL15_OPMODE_FIXED; eFunc = EL15_FUNC_VOLT; }
        else if (u8M == 0x11U) { eOp = EL15_OPMODE_FIXED; eFunc = EL15_FUNC_RES;  }
        else if (u8M == 0x19U) { eOp = EL15_OPMODE_FIXED; eFunc = EL15_FUNC_POW;  }
        else if (u8M == 0x02U) { eOp = EL15_OPMODE_BATT;  eFunc = EL15_FUNC_CURR; }
        else if (u8M == 0x0AU) { eOp = EL15_OPMODE_DCR;   eFunc = EL15_FUNC_CURR; }
        else return;
        // P1: Force load OFF before mode switch
        xEl15CtrlSetLoad(psC, false);
        psC->eOpMode = eOp;
        psC->eFunc   = eFunc;
        vSendRsp(psAtk, 0x03U, pu8Dat, 1U);
        break;
    }
    case 0x04U: { // Setpoint (float32 for active basic mode)
        if (u8Len != 4U || !bEl15ScpiLockAllowsChan(1U)) return;
        float fVal = fGetF32Le(pu8Dat);
        if (!isfinite(fVal)) return;
        if (psC->eFunc == EL15_FUNC_CURR && fVal >= EL15_CURR_MIN && fVal <= EL15_CURR_MAX) {
            psC->fCurr_A = fVal;
        } else if (psC->eFunc == EL15_FUNC_VOLT && fVal >= EL15_VOLT_MIN && fVal <= EL15_VOLT_MAX) {
            psC->fVolt_V = fVal;
        } else if (psC->eFunc == EL15_FUNC_RES && fVal >= EL15_RES_MIN && fVal <= EL15_RES_MAX) {
            psC->fRes_Ohm = fVal;
        } else if (psC->eFunc == EL15_FUNC_POW && fVal >= EL15_POW_MIN && fVal <= EL15_POW_MAX) {
            psC->fPow_W = fVal;
        } else {
            return;
        }
        vSendRsp(psAtk, 0x04U, pu8Dat, 4U);
        break;
    }
    case 0x05U: { // Set CAP discharge current (float32 A)
        if (u8Len != 4U || !bEl15ScpiLockAllowsChan(1U)) return;
        float fVal = fGetF32Le(pu8Dat);
        if (!isfinite(fVal) || fVal < EL15_CURR_MIN || fVal > EL15_CURR_MAX) return;
        psC->fBatt_A = fVal;
        vSendRsp(psAtk, 0x05U, pu8Dat, 4U);
        break;
    }
    case 0x06U: { // Set BLE name (10 B NUL-padded, 1..9 strict [A-Za-z0-9_-] chars; D-04)
        if (u8Len == 0U || u8Len > 10U || !bEl15ScpiLockAllowsChan(1U)) return;
        uint8_t u8Copy = 0U;
        while (u8Copy < u8Len && u8Copy < 9U && pu8Dat[u8Copy] != 0U) {
            if (!bValidBleNameChar(pu8Dat[u8Copy])) return;
            u8Copy++;
        }
        if (u8Copy == 0U) return;
        memcpy(psC->acBleName, pu8Dat, u8Copy);
        psC->acBleName[u8Copy] = '\0';
        psC->bBleNameDirty   = true;
        vSendRsp(psAtk, 0x06U, pu8Dat, u8Len);
        break;
    }
    case 0x07U: { // Get BLE name (10 B NUL-padded)
        uint8_t au8Nm[10];
        memset(au8Nm, 0, sizeof(au8Nm));
        strncpy((char *)au8Nm, psC->acBleName, 9U);
        vSendRsp(psAtk, 0x07U, au8Nm, 10U);
        break;
    }
    case 0x08U: { // Real-time 22-byte telemetry block
        uint8_t au8Rt[22];
        memset(au8Rt, 0, sizeof(au8Rt));
        vPutU16Le(&au8Rt[0],  u16BuildStateWord(psC));
        vPutF32Le(&au8Rt[2],  psC->sMeas.fVolt_V);
        vPutF32Le(&au8Rt[6],  psC->sMeas.fCurr_A);
        if (psC->eOpMode == EL15_OPMODE_BATT) {
            vPutI32Le(&au8Rt[10], (int32_t)psC->sMeas.fElapsed_s);
            vPutF32Le(&au8Rt[14], psC->sMeas.fEnergy_Wh * 1000.0f); // mWh
            vPutF32Le(&au8Rt[18], psC->sMeas.fCharge_Ah * 1000.0f); // mAh
        } else if (psC->eOpMode == EL15_OPMODE_DCR) {
            vPutF32Le(&au8Rt[10], psC->fDcrI1_A);
            vPutF32Le(&au8Rt[14], psC->fDcrI2_A);
            vPutF32Le(&au8Rt[18], psC->sMeas.fDcr_Ohm * 1000.0f); // mOhm
        } else {
            float fSet = (psC->eFunc == EL15_FUNC_CURR) ? psC->fCurr_A :
                         (psC->eFunc == EL15_FUNC_VOLT) ? psC->fVolt_V :
                         (psC->eFunc == EL15_FUNC_RES)  ? psC->fRes_Ohm : psC->fPow_W;
            vPutI32Le(&au8Rt[10], (int32_t)psC->sMeas.fElapsed_s);
            vPutF32Le(&au8Rt[14], psC->sMeas.fTemp_degC);
            vPutF32Le(&au8Rt[18], fSet);
        }
        vSendRsp(psAtk, 0x08U, au8Rt, 22U);
        break;
    }
    case 0x09U: { // Control byte: bit0=panel_lock, bit1=clear_alarm, bit2=load_on
        if (u8Len != 1U) return;
        uint8_t u8Ctrl = pu8Dat[0];
        bool bWantLock = (u8Ctrl & 0x01U) != 0U;
        bool bWantClr  = (u8Ctrl & 0x02U) != 0U;
        bool bWantOn   = (u8Ctrl & 0x04U) != 0U;
        if (!bEl15ScpiLockAllowsChan(1U)) {
            // R2-03: Block load ON, alarm clear, or panel-lock mutation when USB holds lease;
            // still permit P1 safety emergency Load OFF when no other state is mutated.
            if (bWantOn || bWantClr || (bWantLock != psC->bPanelLocked)) {
                return;
            }
            (void)xEl15CtrlSetLoad(psC, false);
            uint8_t u8Echo = (uint8_t)((psC->bPanelLocked ? 0x01U : 0U) | (psC->bLoadOn ? 0x04U : 0U));
            vSendRsp(psAtk, 0x09U, &u8Echo, 1U);
            break;
        }
        psC->bPanelLocked = bWantLock;
        if (bWantClr) {
            vEl15SafetyClear(&psC->sSafety);
        }
        // P1: el15_ctrl_set_load rejects ON if fault still latched
        if (xEl15CtrlSetLoad(psC, bWantOn) == 0 && bWantOn) {
            psC->bLoadStartedRemote = true;
        }
        uint8_t u8Echo = (uint8_t)((psC->bPanelLocked ? 0x01U : 0U) | (psC->bLoadOn ? 0x04U : 0U));
        vSendRsp(psAtk, 0x09U, &u8Echo, 1U);
        break;
    }
    case 0x0AU: { // Get CAP discharge current (float32 A)
        uint8_t au8Cap[4];
        vPutF32Le(au8Cap, (float)psC->fBatt_A);
        vSendRsp(psAtk, 0x0AU, au8Cap, 4U);
        break;
    }
    default:
        break;
    }
}

void vEl15AtkInit(el15_atk_proto_t *psAtk, el15_ctrl_t *psCtrl,
                  el15_atk_write_fn pfWrite, void *pvUd, uint8_t u8HwVer_x10)
{
    if (!psAtk) return;
    memset(psAtk, 0, sizeof(*psAtk));
    psAtk->psCtrl       = psCtrl;
    psAtk->pfWrite      = pfWrite;
    psAtk->pvUd         = pvUd;
    psAtk->u8HwVer_x10  = (u8HwVer_x10 == 0U) ? 20U : u8HwVer_x10;
    psAtk->u8AppVer_x10 = 18U; // Report 1.8 compatibility to atk-xtool
}

bool bEl15AtkFeedByte(el15_atk_proto_t *psAtk, uint8_t u8Byte, uint32_t u32Now_ms)
{
    if (!psAtk || !psAtk->psCtrl) return false;

    // P2: Expire stale partial binary frames so a dropped BLE byte never wedges SCPI
    if (psAtk->u8Pos > 0U && (u32Now_ms - psAtk->u32LastByte_ms) > el15ATK_TIMEOUT_MS) {
        psAtk->u8Pos      = 0U;
        psAtk->u8Expected = 0U;
        psAtk->u32FramesErr++;
    }

    if (psAtk->u8Pos == 0U) {
        if (u8Byte != el15ATK_MAGIC_REQ) {
            return false; // Not an atk-xtool frame -> route to SCPI ASCII parser
        }
        psAtk->au8Rx[0]       = u8Byte;
        psAtk->u8Pos          = 1U;
        psAtk->u8Expected     = 6U; // Minimum frame length (N=0)
        psAtk->u32LastByte_ms = u32Now_ms;
        return true;
    }

    psAtk->u32LastByte_ms = u32Now_ms;
    psAtk->au8Rx[psAtk->u8Pos++] = u8Byte;

    if (psAtk->u8Pos == 5U) {
        uint8_t u8Len = psAtk->au8Rx[4];
        if (u8Len > el15ATK_MAX_DATA) {
            psAtk->u8Pos      = 0U;
            psAtk->u8Expected = 0U;
            psAtk->u32FramesErr++;
            return true;
        }
        psAtk->u8Expected = (uint8_t)(6U + u8Len);
    }

    if (psAtk->u8Pos >= psAtk->u8Expected) {
        uint8_t u8Sum = u8El15AtkChecksum(psAtk->au8Rx, (uint32_t)(psAtk->u8Expected - 1U));
        if (u8Sum == psAtk->au8Rx[psAtk->u8Expected - 1U]) {
            vHandleFrame(psAtk);
        } else {
            psAtk->u32FramesErr++;
        }
        psAtk->u8Pos      = 0U;
        psAtk->u8Expected = 0U;
    }
    return true;
}

#endif // EL15_ENABLE_ATK_PROTO
