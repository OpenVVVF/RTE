#include "Inverter/Control/C2SelfTest.h"

#include "Inverter/Command/CommandContext.h"
#include "Inverter/Command/CommandInterface.h"
#include "Inverter/Control/ControlSupervisor.h"
#include "Inverter/Control/CoprocessorFaults.h"
#include "Inverter/Control/FocControlManager.h"
#include "Inverter/Control/OpenLoopController.h"
#include "Inverter/Drivers/CAN/CanBus.h"
#include "Inverter/Drivers/CAN/CanSession.h"
#include "Inverter/Drivers/CAN/FdcanFault.h"
#include "Inverter/Drivers/PWM/pwm.h"
#include "Inverter/Drivers/Sensors/ApplicationSensors.h"
#include "Inverter/Drivers/Sensors/DcLinkVoltageSensor.h"
#include "Inverter/Drivers/Sensors/MAX22530.h"
#include "Inverter/Drivers/Sensors/PhaseCurrentADC.h"
#include "Inverter/Drivers/Storage/cy15b102q_driver.h"
#include "Inverter/Telemetry.h"
#include "Inverter/platform_api.h"

#include "fdcan.h"
#include "i2c.h"
#include "main.h"
#include "spi.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

using Inverter::ControlSupervisor;

constexpr uint32_t CAN_REQUEST_ID = 0x6D0U;
constexpr uint32_t CAN_REPLY_ID = 0x6E0U;
constexpr uint32_t CAN_BEACON_ID = 0x6F0U;

uint32_t s_passed;
uint32_t s_failed;

void result(const char* name, bool ok) {
    Telemetry::printf("[C2TEST] %s %s", ok ? "PASS" : "FAIL", name);
    if (ok) ++s_passed;
    else ++s_failed;
}

void waitMs(uint32_t duration_ms) {
    const uint32_t start = HAL_GetTick();
    while ((HAL_GetTick() - start) < duration_ms) HAL_Delay(1);
}

bool outputsSafe() {
    return !ControlSupervisor::instance().isRunning() &&
           !Inverter::focControlManager().isRunning() &&
           !Inverter::openLoopController().isRunning() &&
           !platform_control_outputs_enabled() &&
           (TIM1->BDTR & TIM_BDTR_MOE) == 0U && TIM1->CCER == 0U;
}

bool refInWindow(uint32_t raw) {
    const float volts = static_cast<float>(raw) * (3.3f / 65535.0f);
    return volts >= 1.4f && volts <= 1.9f;
}

void printRef(const char* name, uint32_t raw) {
    Telemetry::printf("[C2TEST] %s raw=%lu ref=%.3f V", name,
                      static_cast<unsigned long>(raw),
                      static_cast<double>(static_cast<float>(raw) * (3.3f / 65535.0f)));
}

void testCoreAndAnalog() {
    result("CORE.TIM1_ISR", PWM_IsUpdateInterruptRunning());
    float iu = 0.0f, iv = 0.0f, iw = 0.0f;
    result("CORE.PHASE_ADC", Inverter::phaseCurrentADC().latest(iu, iv, iw));
    result("CORE.COPROCESSOR_LINK", Inverter::CoprocessorFaults::instance().fresh());

    const bool vos = __HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY) != 0U;
    const bool pvd = __HAL_PWR_GET_FLAG(PWR_FLAG_PVDO) != 0U;
    const bool avd = __HAL_PWR_GET_FLAG(PWR_FLAG_AVDO) != 0U;
    Telemetry::printf("[C2TEST] supply VOSRDY=%u PVD=%u AVD=%u",
                      vos ? 1U : 0U, pvd ? 1U : 0U, avd ? 1U : 0U);
    result("CORE.MCU_SUPPLY", vos && !pvd && !avd);

    auto& current = Inverter::phaseCurrentADC();
    const uint32_t uref = current.lastRawURef();
    const uint32_t vref = current.lastRawVRef();
    const uint32_t dcref = Inverter::appSensors().dcLinkRefCounts();
    printRef("CURREF.U", uref);
    printRef("CURREF.V", vref);
    printRef("CURREF.DCLINK", dcref);
    result("CURREF.U_1P4_TO_1P9V", refInWindow(uref));
    result("CURREF.V_1P4_TO_1P9V", refInWindow(vref));
    result("CURREF.DCLINK_1P4_TO_1P9V",
           Inverter::appSensors().dcLinkSeq() != 0U && refInWindow(dcref));
    Telemetry::printf("[C2TEST] current offsets valid=%u U=%.3f V=%.3f",
                      current.offsetValid() ? 1U : 0U,
                      static_cast<double>(current.lastOffsetU()),
                      static_cast<double>(current.lastOffsetV()));
}

void testIgbtTemperatures() {
    auto& sensors = Inverter::appSensors();
    for (uint8_t ch = 0U; ch < Inverter::ApplicationSensors::BOARD_CHANNELS; ++ch) {
        bool enabled = false;
        bool out_of_range = false;
        uint8_t type = 0U;
        float volts = NAN;
        float ohms = NAN;
        float temp_c = NAN;
        sensors.channelStatus(ch, enabled, type, volts, ohms, temp_c, out_of_range);
        const bool ok = enabled && !out_of_range && std::isfinite(volts) &&
                        volts > 0.02f && volts < 3.25f && std::isfinite(temp_c) &&
                        temp_c >= -40.0f && temp_c <= 180.0f;
        Telemetry::printf("[C2TEST] IGBT temp %u enabled=%u type=%s volts=%.3f ohms=%.1f temp=%.2f C range_fault=%u",
                          ch + 1U, enabled ? 1U : 0U,
                          Inverter::ApplicationSensors::typeName(type),
                          static_cast<double>(volts), static_cast<double>(ohms),
                          static_cast<double>(temp_c), out_of_range ? 1U : 0U);
        char label[32];
        std::snprintf(label, sizeof(label), "IGBT_TEMP.%u", ch + 1U);
        result(label, ok);
    }
}

void testMax22530() {
    auto& adc = Inverter::dcLinkVoltageSensor().adc();
    uint16_t product = 0U;
    uint16_t raw[4] = {};
    const bool product_ok = adc.readRegister(0x00U, product);
    const bool id_ok = product_ok && (product & 0x007FU) == 0x0001U;
    const bool burst_ok = adc.burstReadRaw(raw);
    Telemetry::printf("[C2TEST] MAX prod=0x%04X raw=%u,%u,%u,%u", product,
                      raw[0], raw[1], raw[2], raw[3]);
    result("MAX22530.SPI_PRODUCT_ID", id_ok);
    result("MAX22530.BURST_READ", burst_ok);

    const uint32_t irq0 = adc.irqCount();
    const uint32_t dma0 = adc.dmaCompleteCount();
    const uint32_t err0 = adc.dmaErrorCount();
    waitMs(60U);
    const uint32_t irq_delta = adc.irqCount() - irq0;
    const uint32_t dma_delta = adc.dmaCompleteCount() - dma0;
    Telemetry::printf("[C2TEST] MAX stream irq_delta=%lu dma_delta=%lu err=%lu crc=%lu",
                      static_cast<unsigned long>(irq_delta),
                      static_cast<unsigned long>(dma_delta),
                      static_cast<unsigned long>(adc.dmaErrorCount()),
                      static_cast<unsigned long>(adc.crcErrorCount()));
    result("MAX22530.CONVERSION_STREAM",
           irq_delta > 0U && dma_delta > 0U && adc.dmaErrorCount() == err0);
}

uint8_t sensirionCrc(const uint8_t* data, size_t length) {
    uint8_t crc = 0xFFU;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 0x80U) ? static_cast<uint8_t>((crc << 1U) ^ 0x31U)
                                : static_cast<uint8_t>(crc << 1U);
        }
    }
    return crc;
}

void testI2c() {
    constexpr uint8_t STS_ADDR = 0x44U;
    uint8_t command = 0xFDU;
    uint8_t response[3] = {};
    bool temp_read = HAL_I2C_Master_Transmit(&hi2c5, STS_ADDR << 1U, &command, 1U, 20U) == HAL_OK;
    if (temp_read) {
        waitMs(10U);
        temp_read = HAL_I2C_Master_Receive(&hi2c5, STS_ADDR << 1U, response, sizeof(response), 20U) == HAL_OK;
    }
    const bool crc_ok = temp_read && sensirionCrc(response, 2U) == response[2];
    const uint16_t raw = static_cast<uint16_t>((response[0] << 8U) | response[1]);
    const float temp_c = -45.0f + 175.0f * static_cast<float>(raw) / 65535.0f;
    const bool temp_ok = crc_ok && temp_c >= -40.0f && temp_c <= 125.0f;
    Telemetry::printf("[C2TEST] STS41A addr=0x44 raw=0x%04X crc=%s temp=%.3f C",
                      raw, crc_ok ? "ok" : "bad", static_cast<double>(temp_c));
    result("I2C5.STS41A_TEMP", temp_ok);

    constexpr uint8_t TPS_ADDR = 0x30U;
    uint8_t address_reg = 0U;
    const bool address_ok = HAL_I2C_Mem_Read(&hi2c4, TPS_ADDR << 1U, 0xF9U,
        I2C_MEMADD_SIZE_8BIT, &address_reg, 1U, 20U) == HAL_OK;
    const bool identity_ok = address_ok && (address_reg & 0x7FU) == TPS_ADDR;
    Telemetry::printf("[C2TEST] TPS389006 I2CADDR=0x%02X expected=0x30", address_reg);
    result("I2C4.TPS389006_IDENTITY", identity_ok);

    uint8_t status = 0U;
    bool adc_ok = HAL_I2C_Mem_Read(&hi2c4, TPS_ADDR << 1U, 0x30U,
        I2C_MEMADD_SIZE_8BIT, &status, 1U, 20U) == HAL_OK;
    for (uint8_t ch = 0U; ch < 6U; ++ch) {
        uint8_t adc = 0U;
        const bool read = HAL_I2C_Mem_Read(&hi2c4, TPS_ADDR << 1U, 0x40U + ch,
            I2C_MEMADD_SIZE_8BIT, &adc, 1U, 20U) == HAL_OK;
        adc_ok = adc_ok && read;
        if (read) {
            Telemetry::printf("[C2TEST] TPS389006 MON%u adc=0x%02X input=%.3f V", ch + 1U, adc,
                              static_cast<double>(0.2f + static_cast<float>(adc) * 0.005f));
        } else {
            Telemetry::printf("[C2TEST] TPS389006 MON%u read failed", ch + 1U);
        }
    }
    Telemetry::printf("[C2TEST] TPS389006 VMON_STAT=0x%02X", status);
    result("I2C4.TPS389006_ADC", adc_ok);
}

void testFram() {
    CY15B102Q_HandleTypeDef fram = {
        &hspi4,
        FRAM_CS_GPIO_Port, FRAM_CS_Pin,
        FRAM_WP_GPIO_Port, FRAM_WP_Pin,
        FRAM_HOLD_GPIO_Port, FRAM_HOLD_Pin,
    };
    const uint32_t errors0 = CY15B102Q_GetErrorCount();
    const bool id_ok = CY15B102Q_Init(&fram) == HAL_OK;
    const uint64_t id = CY15B102Q_ReadID(&fram);
    Telemetry::printf("[C2TEST] FRAM id_lo=0x%08lX id_hi=0x%08lX",
                      static_cast<unsigned long>(id & 0xFFFFFFFFULL),
                      static_cast<unsigned long>(id >> 32));
    result("FRAM.JEDEC_ID", id_ok);
    if (!id_ok) return;

    constexpr uint32_t ADDRESS = CY15B102Q_SIZE - 64U;
    uint8_t original[64];
    uint8_t pattern[64];
    uint8_t verify[64];
    CY15B102Q_Read(&fram, ADDRESS, original, sizeof(original));
    bool patterns_ok = true;
    for (uint8_t pass = 0U; pass < 2U; ++pass) {
        for (uint8_t i = 0U; i < sizeof(pattern); ++i) {
            pattern[i] = static_cast<uint8_t>((i * 37U + pass * 0xA5U) ^ 0xC3U);
        }
        CY15B102Q_Write(&fram, ADDRESS, pattern, sizeof(pattern));
        CY15B102Q_Read(&fram, ADDRESS, verify, sizeof(verify));
        if (std::memcmp(pattern, verify, sizeof(pattern)) != 0) patterns_ok = false;
    }
    CY15B102Q_Write(&fram, ADDRESS, original, sizeof(original));
    CY15B102Q_Read(&fram, ADDRESS, verify, sizeof(verify));
    const bool restored = std::memcmp(original, verify, sizeof(original)) == 0;
    const uint32_t error_delta = CY15B102Q_GetErrorCount() - errors0;
    Telemetry::printf("[C2TEST] FRAM scratch=0x%05lX bytes=%u patterns=%u restored=%u errors=%lu",
                      static_cast<unsigned long>(ADDRESS), static_cast<unsigned>(sizeof(pattern)),
                      patterns_ok ? 1U : 0U, restored ? 1U : 0U,
                      static_cast<unsigned long>(error_delta));
    result("FRAM.WRITE_READ_RESTORE", patterns_ok && restored && error_delta == 0U);
}

uint8_t canChecksum(const uint8_t data[8]) {
    uint8_t value = 0U;
    for (uint8_t i = 0U; i < 7U; ++i) value ^= data[i];
    return value;
}

FDCAN_HandleTypeDef* mainCanHandle(uint8_t bus) {
    return bus == 0U ? &hfdcan1 : &hfdcan2;
}

bool startMainCan(uint8_t bus) {
    FDCAN_HandleTypeDef* handle = mainCanHandle(bus);
    (void)HAL_FDCAN_Stop(handle);
    (void)HAL_FDCAN_DeInit(handle);
    handle->Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    handle->Init.Mode = FDCAN_MODE_NORMAL;
    handle->Init.AutoRetransmission = ENABLE;
    handle->Init.NominalPrescaler = 8U;
    handle->Init.NominalSyncJumpWidth = 4U;
    handle->Init.NominalTimeSeg1 = 17U;
    handle->Init.NominalTimeSeg2 = 6U;
    handle->Init.MessageRAMOffset = bus == 0U ? 256U : 0U;
    handle->Init.StdFiltersNbr = 0U;
    handle->Init.ExtFiltersNbr = 0U;
    handle->Init.RxFifo0ElmtsNbr = 32U;
    handle->Init.RxFifo0ElmtSize = FDCAN_DATA_BYTES_8;
    handle->Init.RxFifo1ElmtsNbr = 0U;
    handle->Init.RxBuffersNbr = 0U;
    handle->Init.TxEventsNbr = 0U;
    handle->Init.TxBuffersNbr = 0U;
    handle->Init.TxFifoQueueElmtsNbr = 16U;
    handle->Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    handle->Init.TxElmtSize = FDCAN_DATA_BYTES_8;
    return HAL_FDCAN_Init(handle) == HAL_OK &&
           HAL_FDCAN_ConfigGlobalFilter(handle,
               FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_ACCEPT_IN_RX_FIFO0,
               FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) == HAL_OK &&
           HAL_FDCAN_Start(handle) == HAL_OK;
}

bool validCanFrame(uint8_t bus, uint32_t kind, uint8_t kind_byte,
                   const FDCAN_RxHeaderTypeDef& header, const uint8_t data[8]) {
    return header.Identifier == kind + bus && header.IdType == FDCAN_STANDARD_ID &&
           header.RxFrameType == FDCAN_DATA_FRAME && header.DataLength == FDCAN_DLC_BYTES_8 &&
           data[0] == kind_byte && data[1] == bus && data[7] == canChecksum(data);
}

void sendCanRequest(uint8_t bus, uint8_t seq) {
    FDCAN_HandleTypeDef* handle = mainCanHandle(bus);
    if (HAL_FDCAN_GetTxFifoFreeLevel(handle) == 0U) return;
    uint8_t data[8] = {0xC2U, bus, seq, static_cast<uint8_t>(0xA5U ^ seq),
                       0x5AU, 0x00U, 0xC2U, 0U};
    data[7] = canChecksum(data);
    FDCAN_TxHeaderTypeDef header = {};
    header.Identifier = CAN_REQUEST_ID + bus;
    header.IdType = FDCAN_STANDARD_ID;
    header.TxFrameType = FDCAN_DATA_FRAME;
    header.DataLength = FDCAN_DLC_BYTES_8;
    header.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    header.BitRateSwitch = FDCAN_BRS_OFF;
    header.FDFormat = FDCAN_CLASSIC_CAN;
    header.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    (void)HAL_FDCAN_AddMessageToTxFifoQ(handle, &header, data);
}

void receiveCan(uint8_t bus, bool& main_to_cp, bool& cp_to_main) {
    FDCAN_HandleTypeDef* handle = mainCanHandle(bus);
    while (HAL_FDCAN_GetRxFifoFillLevel(handle, FDCAN_RX_FIFO0) > 0U) {
        FDCAN_RxHeaderTypeDef header;
        uint8_t data[8];
        if (HAL_FDCAN_GetRxMessage(handle, FDCAN_RX_FIFO0, &header, data) != HAL_OK) break;
        if (validCanFrame(bus, CAN_REPLY_ID, 0xC3U, header, data)) main_to_cp = true;
        if (validCanFrame(bus, CAN_BEACON_ID, 0xC4U, header, data)) cp_to_main = true;
    }
}

void restoreCan() {
    for (uint8_t bus = 0U; bus < 2U; ++bus) (void)HAL_FDCAN_Stop(mainCanHandle(bus));
    (void)Inverter::canBus().init();
    (void)Inverter::canSession().init();
    (void)Inverter::fdcanFaultInit();
}

void testCan() {
    HAL_GPIO_WritePin(CANBUS_POWER_ENABLE_GPIO_Port, CANBUS_POWER_ENABLE_Pin, GPIO_PIN_SET);
    waitMs(20U);
    HAL_NVIC_DisableIRQ(FDCAN1_IT0_IRQn);
    HAL_NVIC_DisableIRQ(FDCAN2_IT0_IRQn);
    HAL_NVIC_DisableIRQ(FDCAN1_IT1_IRQn);
    HAL_NVIC_DisableIRQ(FDCAN2_IT1_IRQn);

    bool started[2] = {};
    for (uint8_t bus = 0U; bus < 2U; ++bus) started[bus] = startMainCan(bus);
    Telemetry::printf("[C2TEST] CAN triggering coprocessor diagnostic window");
    Telemetry::printf("!C2CAN");
    waitMs(200U);

    bool main_to_cp[2] = {};
    bool cp_to_main[2] = {};
    uint8_t seq = 0U;
    uint32_t last_send = 0U;
    const uint32_t start = HAL_GetTick();
    while ((HAL_GetTick() - start) < 1200U) {
        const uint32_t now = HAL_GetTick();
        if ((now - last_send) >= 20U) {
            last_send = now;
            ++seq;
            for (uint8_t bus = 0U; bus < 2U; ++bus) if (started[bus]) sendCanRequest(bus, seq);
        }
        for (uint8_t bus = 0U; bus < 2U; ++bus) {
            if (started[bus]) receiveCan(bus, main_to_cp[bus], cp_to_main[bus]);
        }
        HAL_Delay(1);
    }

    for (uint8_t bus = 0U; bus < 2U; ++bus) {
        const char* name = bus == 0U ? "A" : "B";
        Telemetry::printf("[C2TEST] CAN.%s controller_started=%u PSR=0x%02lX", name,
                          started[bus] ? 1U : 0U,
                          static_cast<unsigned long>(mainCanHandle(bus)->Instance->PSR));
        char label[40];
        std::snprintf(label, sizeof(label), "CAN.%s.MAIN_TO_COPROC", name);
        result(label, started[bus] && main_to_cp[bus]);
        std::snprintf(label, sizeof(label), "CAN.%s.COPROC_TO_MAIN", name);
        result(label, started[bus] && cp_to_main[bus]);
    }
    restoreCan();
}

void runSelfTest(bool can_only) {
    if (!outputsSafe()) {
        Telemetry::printf("[C2TEST] REFUSED: stop control/FOC/open-loop and require MOE=0 CCER=0");
        return;
    }
    s_passed = 0U;
    s_failed = 0U;
    Telemetry::printf("[C2TEST] START %s", can_only ? "CAN" : "ALL");
    if (!can_only) {
        testCoreAndAnalog();
        testIgbtTemperatures();
        testMax22530();
        testI2c();
        testFram();
    }
    testCan();
    Telemetry::printf("[C2TEST] SUMMARY pass=%lu fail=%lu",
                      static_cast<unsigned long>(s_passed), static_cast<unsigned long>(s_failed));
    if (!can_only) Telemetry::printf("[C2TEST] Communication/data tests do not replace calibrated accuracy checks");
}

class C2SelfTestCommand : public CommandInterface {
public:
    C2SelfTestCommand()
      : CommandInterface("c2selftest", "Non-actuating peripheral self-test: core, sensors, I2C, FRAM and bidirectional CAN") {}
    void execute(const ArgValue*, CommandContext&) override { runSelfTest(false); }
};

class C2CanTestCommand : public CommandInterface {
public:
    C2CanTestCommand()
      : CommandInterface("c2cantest", "Test main/coprocessor bidirectional traffic on CAN A and CAN B") {}
    void execute(const ArgValue*, CommandContext&) override { runSelfTest(true); }
};

C2SelfTestCommand s_self_test;
C2CanTestCommand s_can_test;

} // namespace

void registerC2SelfTestCommands(CommandManager& mgr) {
    mgr.registerCommand(&s_self_test);
    mgr.registerCommand(&s_can_test);
}
