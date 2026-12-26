// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_adc_drv.h — Auto-detecting 24-bit SPI4 ADC driver (HW 1.x SC1641 / HW 2.x LTD2220)
// Verified SPI4 protocols from v1_seg1 (0x0800142C) and v2_seg1 (0x08001400..0x0800151C).
#ifndef EL15_ADC_DRV_H
#define EL15_ADC_DRV_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    el15ADC_NONE    = 0,
    el15ADC_LTD2220 = 1, // HW 2.x (ADS1220-compatible, up to 2000 SPS Turbo)
    el15ADC_SC1641  = 2, // HW 1.x (AD7793-compatible, up to 940 SPS)
} el15_adc_type_e;

typedef struct {
    void    (*pfCsSet)(bool bHigh, void *pvUd);
    uint8_t (*pfSpiXfer)(uint8_t u8Tx, void *pvUd);
    void    (*pfDelay_ms)(uint32_t u32Ms, void *pvUd);
    void    (*pfSetSpiMode)(uint8_t u8Mode, void *pvUd); // Optional: 1=LTD2220, 3=SC1641
    void     *pvUd;
    el15_adc_type_e eType;
    uint16_t u16Rate_sps;
} el15_adc_drv_t;

// Auto-detect LTD2220 vs SC1641 on SPI4 and configure target SPS (40..2000)
el15_adc_type_e eEl15AdcDetectAndInit(el15_adc_drv_t *psDrv, uint16_t u16Rate_sps);
// Select MUX channel (0=AIN1 local V, 1=AIN2 shunt I, 2=AIN3 4W remote sense)
int             xEl15AdcSetMux(el15_adc_drv_t *psDrv, uint8_t u8Ch);
// Read signed 24-bit sample
int32_t         i32El15AdcRead24(el15_adc_drv_t *psDrv);

#ifdef __cplusplus
}
#endif

#endif // EL15_ADC_DRV_H
