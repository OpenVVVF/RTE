#include "c2_can_diagnostics.h"

#include "fdcan.h"

#include <string.h>

#define C2_CAN_WINDOW_MS 3000U
#define C2_CAN_BEACON_MS 100U
#define C2_CAN_REQUEST_ID 0x6D0U
#define C2_CAN_REPLY_ID 0x6E0U
#define C2_CAN_BEACON_ID 0x6F0U

static uint8_t s_active;
static uint8_t s_started[2];
static uint8_t s_beacon_seq;
static uint32_t s_expires_ms;
static uint32_t s_last_beacon_ms;
static C2CanDiagnosticsStatus s_status;

static FDCAN_HandleTypeDef *bus_handle(uint8_t bus)
{
    return bus == 0U ? &hfdcan3 : &hfdcan2;
}

static uint8_t checksum(const uint8_t data[8])
{
    uint8_t value = 0U;
    for (uint8_t i = 0U; i < 7U; ++i) value ^= data[i];
    return value;
}

static uint8_t valid_frame(uint8_t bus, uint32_t kind,
                           const FDCAN_RxHeaderTypeDef *header,
                           const uint8_t data[8])
{
    return header->Identifier == (uint32_t)(kind + bus) &&
           header->IdType == FDCAN_STANDARD_ID &&
           header->RxFrameType == FDCAN_DATA_FRAME &&
           header->DataLength == FDCAN_DLC_BYTES_8 &&
           data[1] == bus && data[7] == checksum(data);
}

static uint8_t send_frame(uint8_t bus, uint32_t kind, uint8_t data[8])
{
    FDCAN_HandleTypeDef *handle = bus_handle(bus);
    FDCAN_TxHeaderTypeDef header = {0};
    if (!s_started[bus] || HAL_FDCAN_GetTxFifoFreeLevel(handle) == 0U) return 0U;
    data[1] = bus;
    data[7] = 0U;
    data[7] = checksum(data);
    header.Identifier = kind + bus;
    header.IdType = FDCAN_STANDARD_ID;
    header.TxFrameType = FDCAN_DATA_FRAME;
    header.DataLength = FDCAN_DLC_BYTES_8;
    header.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    header.BitRateSwitch = FDCAN_BRS_OFF;
    header.FDFormat = FDCAN_CLASSIC_CAN;
    header.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    return HAL_FDCAN_AddMessageToTxFifoQ(handle, &header, data) == HAL_OK;
}

static void stop_bus(uint8_t bus)
{
    if (s_started[bus]) {
        (void)HAL_FDCAN_Stop(bus_handle(bus));
        s_started[bus] = 0U;
    }
}

static uint8_t start_bus(uint8_t bus)
{
    FDCAN_HandleTypeDef *handle = bus_handle(bus);
    stop_bus(bus);
    (void)HAL_FDCAN_DeInit(handle);
    handle->Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    handle->Init.Mode = FDCAN_MODE_NORMAL;
    handle->Init.AutoRetransmission = ENABLE;
    handle->Init.TransmitPause = DISABLE;
    handle->Init.ProtocolException = DISABLE;
    handle->Init.NominalPrescaler = 12U;
    handle->Init.NominalSyncJumpWidth = 4U;
    handle->Init.NominalTimeSeg1 = 17U;
    handle->Init.NominalTimeSeg2 = 6U;
    handle->Init.StdFiltersNbr = 0U;
    handle->Init.ExtFiltersNbr = 0U;
    handle->Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    if (HAL_FDCAN_Init(handle) != HAL_OK) return 0U;
    if (HAL_FDCAN_ConfigGlobalFilter(handle,
            FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_ACCEPT_IN_RX_FIFO0,
            FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK) return 0U;
    if (HAL_FDCAN_Start(handle) != HAL_OK) return 0U;
    s_started[bus] = 1U;
    return 1U;
}

void C2CanDiagnostics_Request(void)
{
    const uint32_t now = HAL_GetTick();
    ++s_status.requests;
    for (uint8_t bus = 0U; bus < 2U; ++bus) {
        s_status.rx_main[bus] = 0U;
        s_status.tx_reply[bus] = 0U;
        s_status.tx_beacon[bus] = 0U;
    }
    s_active = 0U;
    for (uint8_t bus = 0U; bus < 2U; ++bus) stop_bus(bus);
    s_started[0] = 0U;
    s_started[1] = 0U;
    s_beacon_seq = 0U;
    s_active = start_bus(0U) | start_bus(1U);
    s_expires_ms = now + C2_CAN_WINDOW_MS;
    s_last_beacon_ms = now - C2_CAN_BEACON_MS;
}

void C2CanDiagnostics_Update(void)
{
    if (!s_active) return;
    const uint32_t now = HAL_GetTick();
    if ((int32_t)(now - s_expires_ms) >= 0) {
        stop_bus(0U);
        stop_bus(1U);
        s_active = 0U;
        return;
    }

    for (uint8_t bus = 0U; bus < 2U; ++bus) {
        FDCAN_HandleTypeDef *handle = bus_handle(bus);
        if (!s_started[bus]) continue;
        while (HAL_FDCAN_GetRxFifoFillLevel(handle, FDCAN_RX_FIFO0) > 0U) {
            FDCAN_RxHeaderTypeDef header;
            uint8_t data[8];
            if (HAL_FDCAN_GetRxMessage(handle, FDCAN_RX_FIFO0, &header, data) != HAL_OK) break;
            if (valid_frame(bus, C2_CAN_REQUEST_ID, &header, data) && data[0] == 0xC2U) {
                ++s_status.rx_main[bus];
                data[0] = 0xC3U;
                if (send_frame(bus, C2_CAN_REPLY_ID, data)) ++s_status.tx_reply[bus];
            }
        }
    }

    if ((uint32_t)(now - s_last_beacon_ms) >= C2_CAN_BEACON_MS) {
        s_last_beacon_ms = now;
        ++s_beacon_seq;
        for (uint8_t bus = 0U; bus < 2U; ++bus) {
            uint8_t data[8] = {0xC4U, bus, s_beacon_seq, 0x47U, 0x44U, 0x43U, 0x32U, 0U};
            if (send_frame(bus, C2_CAN_BEACON_ID, data)) ++s_status.tx_beacon[bus];
        }
    }
}

void C2CanDiagnostics_GetStatus(C2CanDiagnosticsStatus *status)
{
    if (status == 0) return;
    *status = s_status;
    status->active = s_active;
    status->started[0] = s_started[0];
    status->started[1] = s_started[1];
}
