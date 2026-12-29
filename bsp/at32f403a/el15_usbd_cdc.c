// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_usbd_cdc.c — Zero-heap AT32F403A USBD (0x40005C00) Full-Speed CDC-ACM driver
// Verified against Artery at32f403a_407_usb.{h,c} and at32f403a_407_crm.{h,c}.
#include "el15_usbd_cdc.h"
#include "at32_regs.h"

#include <stddef.h>
#include <stdint.h>

// USB endpoint register bits (verified from at32f403a_407_usb.h)
#define USB_EPT_TX_DIS      0x0000U
#define USB_EPT_TX_STALL    0x0010U
#define USB_EPT_TX_NAK      0x0020U
#define USB_EPT_TX_VALID    0x0030U
#define USB_EPT_TX_MASK     0x0030U
#define USB_EPT_TXTC        0x0080U
#define USB_EPT_TYPE_BULK   0x0000U
#define USB_EPT_TYPE_CTRL   0x0200U
#define USB_EPT_TYPE_INT    0x0600U
#define USB_EPT_SETUPTC     0x0800U
#define USB_EPT_RX_DIS      0x0000U
#define USB_EPT_RX_STALL    0x1000U
#define USB_EPT_RX_NAK      0x2000U
#define USB_EPT_RX_VALID    0x3000U
#define USB_EPT_RX_MASK     0x3000U
#define USB_EPT_RXTC        0x8000U
#define USB_EPT_INVARIANT   0x070FU

#define USB_INT_RST         (1UL << 10)
#define USB_INT_SUSP        (1UL << 11)
#define USB_INT_WKUP        (1UL << 12)
#define USB_INT_TC          (1UL << 15)

// PMA buffer offsets (bytes within 512 B PMA; hardware maps each 16-bit word at 32-bit stride)
#define PMA_EP0_TX_ADDR     0x0040U
#define PMA_EP0_RX_ADDR     0x0080U
#define PMA_EP1_TX_ADDR     0x00C0U
#define PMA_EP2_RX_ADDR     0x0100U
#define PMA_EP3_TX_ADDR     0x0140U

#define CDC_RING_SZ         512U // Power of two
#define CDC_RING_MASK       (CDC_RING_SZ - 1U)

// USB Descriptors (VID 0x1209 pid.codes test PID 0xE115, standard CDC-ACM)
static const uint8_t s_au8DevDesc[18] = {
    18, 0x01, 0x00, 0x02,       // USB 2.0
    0x02, 0x00, 0x00, 64,       // CDC class, EP0 MPS = 64
    0x09, 0x12, 0x15, 0xE1,     // VID 0x1209, PID 0xE115
    0x00, 0x01,                 // bcdDevice 1.00
    1, 2, 3, 1                  // iMfr, iProd, iSer, bNumCfg
};

static const uint8_t s_au8CfgDesc[67] = {
    // Configuration descriptor (67 bytes)
    9, 0x02, 67, 0, 2, 1, 0, 0x80, 250, // Bus-powered, 500 mA
    // Interface 0: CDC Communication (ACM)
    9, 0x04, 0, 0, 1, 0x02, 0x02, 0x01, 0,
    // CDC Header Functional Descriptor
    5, 0x24, 0x00, 0x10, 0x01,
    // CDC Call Management Functional Descriptor
    5, 0x24, 0x01, 0x00, 0x01,
    // CDC ACM Functional Descriptor
    4, 0x24, 0x02, 0x02,
    // CDC Union Functional Descriptor (IF 0 -> IF 1)
    5, 0x24, 0x06, 0x00, 0x01,
    // Endpoint 3 IN (Interrupt, 8 B, 16 ms)
    7, 0x05, 0x83, 0x03, 8, 0, 16,
    // Interface 1: CDC Data
    9, 0x04, 1, 0, 2, 0x0A, 0x00, 0x00, 0,
    // Endpoint 2 OUT (Bulk, 64 B)
    7, 0x05, 0x02, 0x02, 64, 0, 0,
    // Endpoint 1 IN (Bulk, 64 B)
    7, 0x05, 0x81, 0x02, 64, 0, 0
};

static const uint8_t s_au8StrLang[4]  = { 4, 0x03, 0x09, 0x04 };
static const uint8_t s_au8StrMfr[18]  = { 18, 0x03, 'A',0,'l',0,'i',0,'e',0,'n',0,'t',0,'e',0,'k',0 };
static const uint8_t s_au8StrProd[22] = { 22, 0x03, 'E',0,'L',0,'1',0,'5',0,'-',0,'O',0,'p',0,'e',0,'n',0,' ',0 };
// C-02: Per-unit UTF-16LE USB serial descriptor (up to 12 ASCII chars; default "EL150001")
static uint8_t  s_au8StrSer[26]       = { 18, 0x03, 'E',0,'L',0,'1',0,'5',0,'0',0,'0',0,'0',0,'1',0 };
static uint16_t s_u16StrSerLen        = 18U;

static uint8_t  s_au8LineCoding[7] = { 0x00, 0xC2, 0x01, 0x00, 0, 0, 8 }; // 115200 8N1
static uint8_t  s_u8PendingAddr = 0U;
static uint8_t  s_u8ConfigVal   = 0U;
static const uint8_t *s_pu8Ep0Tx = NULL;
static uint16_t s_u16Ep0TxLeft  = 0U;
static bool     s_bEp0OutData   = false;
static bool     s_bEp1TxBusy    = false;
static bool     s_bEp1NeedZlp   = false;
static bool     s_bEp2RxPaused  = false; // A-07: Hardware NAK flow control when RX ring < 64 B free
static bool     s_bSuspended    = false; // A-06: USB bus suspended
static bool     s_bDtr          = false; // A-06: CDC DTR line state
static bool     s_bResetEvent   = false; // A-09: Latched disconnect/reset event for SCPI ring reset

void vEl15UsbdCdcSetSerial(const char *pcSerial)
{
    if (!pcSerial || !pcSerial[0]) return;
    uint16_t u16N = 0U;
    while (pcSerial[u16N] && u16N < 12U) {
        s_au8StrSer[2U + u16N * 2U]      = (uint8_t)pcSerial[u16N];
        s_au8StrSer[2U + u16N * 2U + 1U] = 0U;
        u16N++;
    }
    s_u16StrSerLen = (uint16_t)(2U + u16N * 2U);
    s_au8StrSer[0] = (uint8_t)s_u16StrSerLen;
    s_au8StrSer[1] = 0x03U;
}

static uint8_t  s_au8RxRing[CDC_RING_SZ];
static volatile uint32_t s_u32RxHead = 0U;
static volatile uint32_t s_u32RxTail = 0U;

static uint8_t  s_au8TxRing[CDC_RING_SZ];
static volatile uint32_t s_u32TxHead = 0U;
static volatile uint32_t s_u32TxTail = 0U;

static volatile uint16_t *pu16PmaBtable(uint8_t u8Ep, uint8_t u8Slot)
{
    // Each BTABLE entry has 4 × 16-bit fields at 32-bit stride (16 bytes per EP)
    return (volatile uint16_t *)(uintptr_t)(USBD_PMA_BASE + ((uint32_t)u8Ep * 16UL) + ((uint32_t)u8Slot * 4UL));
}

static void vPmaWrite(uint16_t u16PmaOff, const uint8_t *pu8Src, uint16_t u16Len)
{
    volatile uint16_t *pu16Dst = (volatile uint16_t *)(uintptr_t)(USBD_PMA_BASE + ((uint32_t)u16PmaOff * 2UL));
    uint16_t u16Words = (uint16_t)((u16Len + 1U) >> 1);
    for (uint16_t i = 0U; i < u16Words; i++) {
        uint16_t u16Lo = pu8Src[i * 2U];
        uint16_t u16Hi = ((uint16_t)(i * 2U + 1U) < u16Len) ? pu8Src[i * 2U + 1U] : 0U;
        *pu16Dst = (uint16_t)(u16Lo | (u16Hi << 8));
        pu16Dst += 2;
    }
}

static void vPmaRead(uint16_t u16PmaOff, uint8_t *pu8Dst, uint16_t u16Len)
{
    const volatile uint16_t *pu16Src = (const volatile uint16_t *)(uintptr_t)(USBD_PMA_BASE + ((uint32_t)u16PmaOff * 2UL));
    uint16_t u16Words = (uint16_t)((u16Len + 1U) >> 1);
    for (uint16_t i = 0U; i < u16Words; i++) {
        uint16_t u16W = *pu16Src;
        pu16Src += 2;
        pu8Dst[i * 2U] = (uint8_t)(u16W & 0xFFU);
        if ((uint16_t)(i * 2U + 1U) < u16Len) {
            pu8Dst[i * 2U + 1U] = (uint8_t)(u16W >> 8);
        }
    }
}

static void vEpSetTxStatus(uint8_t u8Ep, uint16_t u16Sts)
{
    uint16_t u16Val = (uint16_t)USBD_EPT(u8Ep);
    uint16_t u16Tog = (u16Val ^ u16Sts) & USB_EPT_TX_MASK;
    USBD_EPT(u8Ep) = (uint32_t)((u16Val & USB_EPT_INVARIANT) | USB_EPT_RXTC | USB_EPT_TXTC | u16Tog);
}

static void vEpSetRxStatus(uint8_t u8Ep, uint16_t u16Sts)
{
    uint16_t u16Val = (uint16_t)USBD_EPT(u8Ep);
    uint16_t u16Tog = (u16Val ^ u16Sts) & USB_EPT_RX_MASK;
    USBD_EPT(u8Ep) = (uint32_t)((u16Val & USB_EPT_INVARIANT) | USB_EPT_RXTC | USB_EPT_TXTC | u16Tog);
}

static void vEpClearRxTc(uint8_t u8Ep)
{
    uint16_t u16Val = (uint16_t)USBD_EPT(u8Ep);
    USBD_EPT(u8Ep) = (uint32_t)((u16Val & USB_EPT_INVARIANT) | USB_EPT_TXTC);
}

static void vEpClearTxTc(uint8_t u8Ep)
{
    uint16_t u16Val = (uint16_t)USBD_EPT(u8Ep);
    USBD_EPT(u8Ep) = (uint32_t)((u16Val & USB_EPT_INVARIANT) | USB_EPT_RXTC);
}

static void vEp0SendChunk(void)
{
    uint16_t u16N = (s_u16Ep0TxLeft > 64U) ? 64U : s_u16Ep0TxLeft;
    if (u16N > 0U && s_pu8Ep0Tx) {
        vPmaWrite(PMA_EP0_TX_ADDR, s_pu8Ep0Tx, u16N);
        s_pu8Ep0Tx     += u16N;
        s_u16Ep0TxLeft -= u16N;
    }
    *pu16PmaBtable(0U, 1U) = u16N;
    vEpSetTxStatus(0U, USB_EPT_TX_VALID);
}

static void vHandleReset(void)
{
    if (s_u8ConfigVal != 0U) {
        s_bResetEvent = true;
    }
    s_u8PendingAddr = 0U;
    s_u8ConfigVal   = 0U;
    s_pu8Ep0Tx      = NULL;
    s_u16Ep0TxLeft  = 0U;
    s_bEp0OutData   = false;
    s_bEp1TxBusy    = false;
    s_bEp1NeedZlp   = false;
    s_bEp2RxPaused  = false;
    s_bSuspended    = false;
    s_bDtr          = false;
    s_u32RxHead     = s_u32RxTail;
    s_u32TxHead     = s_u32TxTail;

    USBD_BUFTBL = 0U;
    // EP0: Control 64B TX / 64B RX (RX_COUNT encoding: BLSIZE=1, NUM_BLOCK=1 -> 64B = 0x8400)
    *pu16PmaBtable(0U, 0U) = PMA_EP0_TX_ADDR;
    *pu16PmaBtable(0U, 1U) = 0U;
    *pu16PmaBtable(0U, 2U) = PMA_EP0_RX_ADDR;
    *pu16PmaBtable(0U, 3U) = 0x8400U;
    USBD_EPT(0U) = USB_EPT_TYPE_CTRL | 0U;
    vEpSetRxStatus(0U, USB_EPT_RX_VALID);
    vEpSetTxStatus(0U, USB_EPT_TX_NAK);

    // EP1: Bulk IN 64B (CDC Data TX)
    *pu16PmaBtable(1U, 0U) = PMA_EP1_TX_ADDR;
    *pu16PmaBtable(1U, 1U) = 0U;
    USBD_EPT(1U) = USB_EPT_TYPE_BULK | 1U;
    vEpSetTxStatus(1U, USB_EPT_TX_NAK);

    // EP2: Bulk OUT 64B (CDC Data RX)
    *pu16PmaBtable(2U, 2U) = PMA_EP2_RX_ADDR;
    *pu16PmaBtable(2U, 3U) = 0x8400U;
    USBD_EPT(2U) = USB_EPT_TYPE_BULK | 2U;
    vEpSetRxStatus(2U, USB_EPT_RX_VALID);

    // EP3: Interrupt IN 8B (CDC Notification)
    *pu16PmaBtable(3U, 0U) = PMA_EP3_TX_ADDR;
    *pu16PmaBtable(3U, 1U) = 0U;
    USBD_EPT(3U) = USB_EPT_TYPE_INT | 3U;
    vEpSetTxStatus(3U, USB_EPT_TX_NAK);

    USBD_DEVADDR = 0x80UL; // Enable function, address 0
}

static void vHandleEp0Setup(void)
{
    uint8_t au8Req[8];
    vPmaRead(PMA_EP0_RX_ADDR, au8Req, 8U);
    uint8_t  u8BmType = au8Req[0];
    uint8_t  u8BReq   = au8Req[1];
    uint16_t u16WVal  = (uint16_t)au8Req[2] | ((uint16_t)au8Req[3] << 8);
    uint16_t u16WLen  = (uint16_t)au8Req[6] | ((uint16_t)au8Req[7] << 8);

    const uint8_t *pu8Reply = NULL;
    uint16_t u16ReplyLen = 0U;
    static const uint8_t s_au8Zero2[2] = { 0U, 0U };

    if ((u8BmType & 0x60U) == 0x00U) { // Standard request
        if (u8BReq == 0x06U) { // GET_DESCRIPTOR
            uint8_t u8Type = (uint8_t)(u16WVal >> 8);
            uint8_t u8Idx  = (uint8_t)(u16WVal & 0xFFU);
            if (u8Type == 0x01U) {
                pu8Reply = s_au8DevDesc; u16ReplyLen = sizeof(s_au8DevDesc);
            } else if (u8Type == 0x02U) {
                pu8Reply = s_au8CfgDesc; u16ReplyLen = sizeof(s_au8CfgDesc);
            } else if (u8Type == 0x03U) {
                if (u8Idx == 0U) { pu8Reply = s_au8StrLang; u16ReplyLen = sizeof(s_au8StrLang); }
                else if (u8Idx == 1U) { pu8Reply = s_au8StrMfr;  u16ReplyLen = sizeof(s_au8StrMfr); }
                else if (u8Idx == 2U) { pu8Reply = s_au8StrProd; u16ReplyLen = sizeof(s_au8StrProd); }
                else                  { pu8Reply = s_au8StrSer;  u16ReplyLen = s_u16StrSerLen; }
            } else {
                vEpSetTxStatus(0U, USB_EPT_TX_STALL);
                vEpSetRxStatus(0U, USB_EPT_RX_VALID);
                return;
            }
        } else if (u8BReq == 0x05U) { // SET_ADDRESS
            s_u8PendingAddr = (uint8_t)(u16WVal & 0x7FU);
        } else if (u8BReq == 0x09U) { // SET_CONFIGURATION
            s_u8ConfigVal = (uint8_t)(u16WVal & 0xFFU);
        } else if (u8BReq == 0x08U) { // GET_CONFIGURATION
            pu8Reply = &s_u8ConfigVal; u16ReplyLen = 1U;
        } else if (u8BReq == 0x00U) { // GET_STATUS
            pu8Reply = s_au8Zero2; u16ReplyLen = 2U;
        }
    } else if ((u8BmType & 0x60U) == 0x20U) { // CDC class request
        if (u8BReq == 0x21U) { // GET_LINE_CODING
            pu8Reply = s_au8LineCoding; u16ReplyLen = sizeof(s_au8LineCoding);
        } else if (u8BReq == 0x20U && u16WLen > 0U) { // SET_LINE_CODING (host->dev OUT data stage)
            s_bEp0OutData = true;
            vEpSetRxStatus(0U, USB_EPT_RX_VALID);
            return;
        } else if (u8BReq == 0x22U) { // SET_CONTROL_LINE_STATE (DTR = bit 0)
            bool bNewDtr = (u16WVal & 1U) != 0U;
            if (s_bDtr && !bNewDtr) {
                s_bResetEvent = true; // Host closed serial port
            }
            s_bDtr = bNewDtr;
        }
    }

    if (u16ReplyLen > u16WLen) {
        u16ReplyLen = u16WLen;
    }
    s_pu8Ep0Tx     = pu8Reply;
    s_u16Ep0TxLeft = u16ReplyLen;
    vEp0SendChunk();
    vEpSetRxStatus(0U, USB_EPT_RX_VALID);
}

static void vKickEp1Tx(void)
{
    if (s_bEp1TxBusy || s_u8ConfigVal == 0U) {
        return;
    }
    uint32_t u32Tail = s_u32TxTail;
    uint32_t u32Head = s_u32TxHead;
    uint32_t u32Avail = u32Head - u32Tail;
    if (u32Avail == 0U) {
        if (s_bEp1NeedZlp) {
            s_bEp1NeedZlp = false;
            *pu16PmaBtable(1U, 1U) = 0U;
            s_bEp1TxBusy = true;
            vEpSetTxStatus(1U, USB_EPT_TX_VALID);
        }
        return;
    }
    uint16_t u16Chunk = (u32Avail > 64U) ? 64U : (uint16_t)u32Avail;
    uint8_t au8Tmp[64];
    for (uint16_t i = 0U; i < u16Chunk; i++) {
        au8Tmp[i] = s_au8TxRing[(u32Tail + i) & CDC_RING_MASK];
    }
    s_u32TxTail = u32Tail + u16Chunk;
    s_bEp1NeedZlp = (u16Chunk == 64U && s_u32TxTail == s_u32TxHead);
    vPmaWrite(PMA_EP1_TX_ADDR, au8Tmp, u16Chunk);
    *pu16PmaBtable(1U, 1U) = u16Chunk;
    s_bEp1TxBusy = true;
    vEpSetTxStatus(1U, USB_EPT_TX_VALID);
}

void vEl15UsbdCdcInit(void)
{
    // Route 48 MHz HICK to USB + enable ACC SOF auto-calibration (valid at 240 MHz SCLK)
    CRM_CTRL  |= (1UL << 0);                          // HICK enable
    while ((CRM_CTRL & (1UL << 1)) == 0UL) {}         // Wait HICK stable
    CRM_MISC1 |= (1UL << 25);                         // HICK48_NODIV
    CRM_MISC3 |= (1UL << 9) | (1UL << 8);             // hick_to_sclk=48M, hick_to_usb=HICK
    CRM_APB2EN |= (1UL << 22);                        // ACC clock enable
    ACC_C1 = 7980UL;
    ACC_C2 = 8000UL;
    ACC_C3 = 8020UL;
    ACC_CTRL1 = 0x03UL;                               // CALON + ENTRIM (USB SOF trim)

    // Enable USBD APB1 clock (bit 23)
    CRM_APB1EN |= (1UL << 23);

    // Force ~50 ms USB detach (D+ pull-up OFF) so host cleanly drops DFU HID and re-enumerates CDC
    USBD_CFG  |= (1UL << 1);  // puo = 1 => 1.5k pull-up OFF
    USBD_CTRL  = 0x0003UL;    // DISUSB=1, CSRST=1
    for (volatile uint32_t i = 0U; i < 2400000UL; i++) {}

    // Power up transceiver (DISUSB=0, CSRST=1), wait t_STARTUP, then release CSRST and enable D+ pull-up
    USBD_CTRL   = 0x0001UL;   // DISUSB=0, CSRST=1
    for (volatile uint32_t i = 0U; i < 10000UL; i++) {}
    USBD_CTRL   = 0x0000UL;   // CSRST=0
    USBD_INTSTS = 0x0000UL;
    vHandleReset();
    USBD_CFG   &= ~(1UL << 1); // puo = 0 => 1.5k D+ pull-up ON
}

void vEl15UsbdCdcPoll(void)
{
    uint32_t u32Sts = USBD_INTSTS;
    if (u32Sts & USB_INT_RST) {
        USBD_INTSTS = ~USB_INT_RST;
        vHandleReset();
    }
    if (u32Sts & USB_INT_SUSP) {
        USBD_INTSTS = ~USB_INT_SUSP;
        if (s_u8ConfigVal != 0U && !s_bSuspended) {
            s_bSuspended  = true;
            s_bResetEvent = true;
        }
    }
    if (u32Sts & USB_INT_WKUP) {
        USBD_INTSTS = ~USB_INT_WKUP;
        s_bSuspended = false;
    }
    // A-07: Drain back-to-back endpoint completions in one poll
    for (uint32_t u32Iter = 0U; u32Iter < 8U && ((u32Sts = USBD_INTSTS) & USB_INT_TC); u32Iter++) {
        uint8_t u8Ep = (uint8_t)(u32Sts & 0x0FU);
        uint16_t u16Epr = (uint16_t)USBD_EPT(u8Ep);
        if (u8Ep == 0U) {
            if (u16Epr & USB_EPT_RXTC) {
                vEpClearRxTc(0U);
                if (u16Epr & USB_EPT_SETUPTC) {
                    s_bEp0OutData = false;
                    vHandleEp0Setup();
                } else {
                    // Data OUT stage (e.g. SET_LINE_CODING payload) -> reply with status ZLP
                    uint16_t u16Cnt = *pu16PmaBtable(0U, 3U) & 0x03FFU;
                    if (u16Cnt == sizeof(s_au8LineCoding)) {
                        vPmaRead(PMA_EP0_RX_ADDR, s_au8LineCoding, u16Cnt);
                    }
                    if (s_bEp0OutData) {
                        s_bEp0OutData  = false;
                        s_pu8Ep0Tx     = NULL;
                        s_u16Ep0TxLeft = 0U;
                        vEp0SendChunk();
                    }
                    vEpSetRxStatus(0U, USB_EPT_RX_VALID);
                }
            }
            if (u16Epr & USB_EPT_TXTC) {
                vEpClearTxTc(0U);
                if (s_u8PendingAddr != 0U) {
                    USBD_DEVADDR = 0x80UL | (uint32_t)s_u8PendingAddr;
                    s_u8PendingAddr = 0U;
                } else if (s_u16Ep0TxLeft > 0U) {
                    vEp0SendChunk();
                }
            }
        } else if (u8Ep == 1U && (u16Epr & USB_EPT_TXTC)) {
            vEpClearTxTc(1U);
            s_bEp1TxBusy = false;
        } else if (u8Ep == 2U && (u16Epr & USB_EPT_RXTC)) {
            vEpClearRxTc(2U);
            uint16_t u16Cnt = *pu16PmaBtable(2U, 3U) & 0x03FFU;
            if (u16Cnt > 64U) u16Cnt = 64U;
            uint8_t au8Tmp[64];
            vPmaRead(PMA_EP2_RX_ADDR, au8Tmp, u16Cnt);
            for (uint16_t i = 0U; i < u16Cnt; i++) {
                if ((s_u32RxHead - s_u32RxTail) < CDC_RING_SZ) {
                    s_au8RxRing[s_u32RxHead & CDC_RING_MASK] = au8Tmp[i];
                    s_u32RxHead++;
                }
            }
            // A-07: Hardware NAK flow control — only re-arm EP2 when >= 64 B free in RX ring
            if ((CDC_RING_SZ - (s_u32RxHead - s_u32RxTail)) >= 64U) {
                s_bEp2RxPaused = false;
                vEpSetRxStatus(2U, USB_EPT_RX_VALID);
            } else {
                s_bEp2RxPaused = true;
            }
        }
    }
    vKickEp1Tx();
}

bool bEl15UsbdCdcReady(void)
{
    return (s_u8ConfigVal != 0U) && !s_bSuspended;
}

bool bEl15UsbdCdcIdle(void)
{
    if (s_u32RxHead != s_u32RxTail || s_u32TxHead != s_u32TxTail ||
        s_bEp1TxBusy || s_u16Ep0TxLeft != 0U) {
        return false;
    }
    return (USBD_INTSTS & (USB_INT_RST | USB_INT_SUSP | USB_INT_WKUP | USB_INT_TC)) == 0U;
}

bool bEl15UsbdCdcTakeResetEvent(void)
{
    bool bEv = s_bResetEvent;
    s_bResetEvent = false;
    return bEv;
}

uint32_t u32El15UsbdCdcRead(uint8_t *pu8Out, uint32_t u32Max)
{
    uint32_t u32N = 0U;
    while (u32N < u32Max && s_u32RxTail != s_u32RxHead) {
        pu8Out[u32N++] = s_au8RxRing[s_u32RxTail & CDC_RING_MASK];
        s_u32RxTail++;
    }
    // A-07: Re-arm EP2 OUT once >= 64 B free in RX ring
    if (s_bEp2RxPaused && (CDC_RING_SZ - (s_u32RxHead - s_u32RxTail)) >= 64U) {
        s_bEp2RxPaused = false;
        vEpSetRxStatus(2U, USB_EPT_RX_VALID);
    }
    return u32N;
}

uint32_t u32El15UsbdCdcWrite(const uint8_t *pu8Data, uint32_t u32Len)
{
    uint32_t u32N = 0U;
    while (u32N < u32Len && (s_u32TxHead - s_u32TxTail) < CDC_RING_SZ) {
        s_au8TxRing[s_u32TxHead & CDC_RING_MASK] = pu8Data[u32N++];
        s_u32TxHead++;
    }
    vKickEp1Tx();
    return u32N;
}

uint8_t u8El15UsbdCdcGetByteBlocking(void)
{
    uint8_t u8Ch = 0U;
    while (u32El15UsbdCdcRead(&u8Ch, 1U) == 0U) {
        vEl15UsbdCdcPoll();
    }
    return u8Ch;
}

void vEl15UsbdCdcPutByteBlocking(uint8_t u8Byte)
{
    while (u32El15UsbdCdcWrite(&u8Byte, 1U) == 0U) {
        vEl15UsbdCdcPoll();
    }
}

void vEl15UsbdCdcFlush(void)
{
    while (s_u32TxTail != s_u32TxHead || s_bEp1TxBusy) {
        vEl15UsbdCdcPoll();
    }
}
