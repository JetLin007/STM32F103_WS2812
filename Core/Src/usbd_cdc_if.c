/*
 * usbd_cdc_if.c - CDC interface callbacks and blocking CDC transmit.
 *
 * RX path (USB IRQ context): OUT packet -> CDC_Itf_Receive() ->
 * CLI_FeedByte() for every byte -> re-arm OUT endpoint.
 * TX path (main-loop context): CLI output -> CDC_Write() -> 64-byte
 * chunks -> USBD_CDC_TransmitPacket(), polling TxState with a timeout.
 */
#include "main.h"
#include "usbd_cdc_if.h"
#include "usbd_ctlreq.h"

/* Defined in usb_device.c */
extern USBD_HandleTypeDef USBD_Device;

/* Full-speed bulk packet size is 64 bytes. */
#define CDC_RX_BUF_SIZE        CDC_DATA_FS_MAX_PACKET_SIZE
#define CDC_TX_CHUNK_SIZE      CDC_DATA_FS_MAX_PACKET_SIZE
#define CDC_TX_TIMEOUT_MS      200U

static uint8_t s_cdc_rx_buffer[CDC_RX_BUF_SIZE];

static USBD_CDC_LineCodingTypeDef s_line_coding = {
    115200U,   /* baud rate (CDC is transparent to the actual UART) */
    0x00U,     /* 1 stop bit */
    0x00U,     /* no parity */
    0x08U      /* 8 data bits */
};

static volatile uint8_t s_dtr_state;
static volatile uint8_t s_open_event;

static int8_t CDC_Itf_Init(void);
static int8_t CDC_Itf_DeInit(void);
static int8_t CDC_Itf_Control(uint8_t cmd, uint8_t *pbuf, uint16_t length);
static int8_t CDC_Itf_Receive(uint8_t *Buf, uint32_t *Len);

USBD_CDC_ItfTypeDef USBD_CDC_fops = {
    CDC_Itf_Init,
    CDC_Itf_DeInit,
    CDC_Itf_Control,
    CDC_Itf_Receive
};

static int8_t CDC_Itf_Init(void)
{
    USBD_CDC_SetTxBuffer(&USBD_Device, NULL, 0U);
    USBD_CDC_SetRxBuffer(&USBD_Device, s_cdc_rx_buffer);
    return USBD_OK;
}

static int8_t CDC_Itf_DeInit(void)
{
    s_dtr_state = 0U;
    return USBD_OK;
}

static int8_t CDC_Itf_Control(uint8_t cmd, uint8_t *pbuf, uint16_t length)
{
    (void)length;

    switch (cmd) {
    case CDC_SET_LINE_CODING:
        s_line_coding.bitrate  = (uint32_t)pbuf[0] |
                                 ((uint32_t)pbuf[1] << 8) |
                                 ((uint32_t)pbuf[2] << 16) |
                                 ((uint32_t)pbuf[3] << 24);
        s_line_coding.format   = pbuf[4];
        s_line_coding.paritytype = pbuf[5];
        s_line_coding.datatype = pbuf[6];
        break;

    case CDC_GET_LINE_CODING:
        pbuf[0] = (uint8_t)(s_line_coding.bitrate);
        pbuf[1] = (uint8_t)(s_line_coding.bitrate >> 8);
        pbuf[2] = (uint8_t)(s_line_coding.bitrate >> 16);
        pbuf[3] = (uint8_t)(s_line_coding.bitrate >> 24);
        pbuf[4] = s_line_coding.format;
        pbuf[5] = s_line_coding.paritytype;
        pbuf[6] = s_line_coding.datatype;
        break;

    case CDC_SET_CONTROL_LINE_STATE: {
        /* No-data class request: pbuf points at the setup packet.
         * wValue bit0 = DTR, bit1 = RTS. A terminal opening the port
         * raises DTR; use its rising edge to reprint the banner. */
        USBD_SetupReqTypedef *req = (USBD_SetupReqTypedef *)(void *)pbuf;
        uint8_t dtr = (req->wValue & 0x0001U) ? 1U : 0U;
        if ((dtr != 0U) && (s_dtr_state == 0U)) {
            s_open_event = 1U;
        }
        s_dtr_state = dtr;
        break;
    }

    case CDC_SEND_ENCAPSULATED_COMMAND:
    case CDC_GET_ENCAPSULATED_RESPONSE:
    case CDC_SET_COMM_FEATURE:
    case CDC_GET_COMM_FEATURE:
    case CDC_CLEAR_COMM_FEATURE:
    case CDC_SEND_BREAK:
    default:
        break;
    }

    return USBD_OK;
}

static int8_t CDC_Itf_Receive(uint8_t *Buf, uint32_t *Len)
{
    uint32_t n = *Len;
    uint32_t i;

    if (n > CDC_RX_BUF_SIZE) {
        n = CDC_RX_BUF_SIZE;
    }

    /* Feed every byte to the transport-independent command line. */
    for (i = 0U; i < n; i++) {
        CLI_FeedByte(Buf[i]);
    }

    /* Re-arm the OUT endpoint for the next packet. */
    USBD_CDC_SetRxBuffer(&USBD_Device, s_cdc_rx_buffer);
    (void)USBD_CDC_ReceivePacket(&USBD_Device);

    return USBD_OK;
}

uint8_t CDC_IsReady(void)
{
    return ((USBD_Device.dev_state == USBD_STATE_CONFIGURED) &&
            (USBD_Device.pClassData != NULL)) ? 1U : 0U;
}

uint8_t CDC_TakeOpenEvent(void)
{
    uint8_t event = s_open_event;
    s_open_event = 0U;
    return event;
}

uint16_t CDC_Write(const uint8_t *buf, uint16_t len)
{
    USBD_CDC_HandleTypeDef *hcdc;
    uint16_t sent = 0U;

    if ((buf == NULL) || (len == 0U) || (CDC_IsReady() == 0U)) {
        return 0U;
    }

    hcdc = (USBD_CDC_HandleTypeDef *)USBD_Device.pClassData;

    while (sent < len) {
        uint16_t chunk = (uint16_t)(len - sent);
        uint32_t tick_start;

        if (chunk > CDC_TX_CHUNK_SIZE) {
            chunk = CDC_TX_CHUNK_SIZE;
        }

        /* Wait for the previous IN transfer (including its ZLP) to finish. */
        tick_start = HAL_GetTick();
        while (hcdc->TxState != 0U) {
            if ((HAL_GetTick() - tick_start) > CDC_TX_TIMEOUT_MS) {
                return sent;
            }
        }

        USBD_CDC_SetTxBuffer(&USBD_Device, (uint8_t *)(void *)(buf + sent),
                             chunk);
        if (USBD_CDC_TransmitPacket(&USBD_Device) != USBD_OK) {
            return sent;
        }

        tick_start = HAL_GetTick();
        while (hcdc->TxState != 0U) {
            if ((HAL_GetTick() - tick_start) > CDC_TX_TIMEOUT_MS) {
                return sent;
            }
        }

        sent = (uint16_t)(sent + chunk);
    }

    return sent;
}
