// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_profile.h — Persistent predefined test profiles (NVS / LittleFS, CRC32)
#ifndef EL15_PROFILE_H
#define EL15_PROFILE_H

#include "el15_ctrl.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define el15PROF_MAX        8U
#define el15PROF_NAME_MAX   16U
#define el15PROF_MAGIC      0x454C5033UL // "ELP3" (8-slot layout with DCR I1/I2)

typedef struct {
    char          acName[el15PROF_NAME_MAX];
    el15_func_e   eFunc;
    el15_opmode_e eOpMode;
    uint32_t      u32Set_mV;
    uint32_t      u32Set_mA;
    uint32_t      u32Set_mOhm;
    uint32_t      u32Set_mW;
    uint32_t      u32Ovp_mV;
    uint32_t      u32Ocp_mA;
    uint32_t      u32Opp_mW;
    uint32_t      u32Uvp_mV;
    uint32_t      u32BattCut_mV;
    uint32_t      u32Timer_s;
    uint32_t      u32DcrI1_mA;
    uint32_t      u32DcrI2_mA;
    uint16_t      u16Otp_degC;
    uint8_t       u8Sense4W;
    uint8_t       u8Valid;
} el15_profile_t;

typedef struct {
    uint32_t       u32Magic;
    uint8_t        u8DefaultIdx;
    uint8_t        u8LastUsedIdx;
    uint8_t        u8HasLastUsed;
    uint8_t        u8Pad;
    el15_profile_t asProf[el15PROF_MAX];
    uint32_t       u32Crc32;
} el15_prof_store_t;

void                  vEl15ProfInit(el15_prof_store_t *psStore);
int                   xEl15ProfSave(el15_prof_store_t *psStore, uint8_t u8Idx, const el15_profile_t *psProf);
void                  vEl15ProfFromCtrl(el15_profile_t *psOut, const el15_ctrl_t *psCtrl, const char *pcName, uint8_t u8Slot);
int                   xEl15ProfDelete(el15_prof_store_t *psStore, uint8_t u8Idx);
int                   xEl15ProfSelect(el15_prof_store_t *psStore, uint8_t u8Idx, el15_ctrl_t *psCtrl);
uint8_t               u8El15ProfStepValid(const el15_prof_store_t *psStore, uint8_t u8Cur, int8_t i8Dir);
const el15_profile_t *psEl15ProfModeBanner(const el15_prof_store_t *psStore, uint8_t *pu8Idx);
bool                  bEl15ProfVerify(const el15_prof_store_t *psStore);

#ifdef __cplusplus
}
#endif

#endif // EL15_PROFILE_H
