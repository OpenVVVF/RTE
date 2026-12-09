#include "telemetry.h"

#include "board.h"
#include "driverlib.h"
extern "C" {
#include "device.h"
}
#include "inverter_protocol/c2000_wire.h"

#define RTE_TELEMETRY_MAX_SIGNALS 32U
#define RTE_TELEMETRY_PAYLOAD_CAP 240U

struct TelemetrySignal {
    char key[33];
    float value;
    uint16_t id;
    bool used;
};

static TelemetrySignal g_signals[RTE_TELEMETRY_MAX_SIGNALS];
static bool g_define_pending;
static uint16_t g_publish_count;
static uint32_t g_sequence;

static bool TelemetryKeyEquals(const char* left, const char* right) {
    uint16_t i = 0;
    while (left[i] != '\0' && right[i] != '\0') {
        if (left[i] != right[i]) return false;
        ++i;
    }
    return left[i] == right[i];
}

static uint16_t TelemetryKeyLength(const char* key) {
    uint16_t len = 0;
    while (len < 32U && key[len] != '\0') ++len;
    return len;
}

static void TelemetryKeyCopy(char* destination, const char* source) {
    uint16_t i = 0;
    while (i < 32U && source[i] != '\0') {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static void SendFrame(uint16_t msg_type, const uint16_t* payload, uint16_t payload_len) {
    uint16_t packet[RTE_TELEMETRY_PAYLOAD_CAP + 18U];
    uint16_t encoded[RTE_TELEMETRY_PAYLOAD_CAP + 21U];
    const size_t packet_len = ivp_c2000_packet_encode(
        msg_type, g_sequence++, RteBoardPwmTicks() * 50UL,
        payload, payload_len, packet, RTE_TELEMETRY_PAYLOAD_CAP + 18U);
    size_t encoded_len;
    size_t i;
    if (packet_len == 0U) return;
    encoded_len = ivp_c2000_cobs_encode(packet, packet_len, encoded,
                                        RTE_TELEMETRY_PAYLOAD_CAP + 21U);
    if (encoded_len == 0U) return;
    for (i = 0; i < encoded_len; ++i) {
        SCI_writeCharBlockingFIFO(SCIA_BASE, encoded[i]);
    }
    SCI_writeCharBlockingFIFO(SCIA_BASE, 0U);
}

static void SendDefinitions(void) {
    uint16_t index = 0;
    while (index < RTE_TELEMETRY_MAX_SIGNALS) {
        uint16_t payload[RTE_TELEMETRY_PAYLOAD_CAP];
        ivp_c2000_builder_t builder;
        uint16_t before;
        ivp_c2000_define_begin(&builder, payload, RTE_TELEMETRY_PAYLOAD_CAP);
        before = index;
        while (index < RTE_TELEMETRY_MAX_SIGNALS) {
            if (!g_signals[index].used) {
                ++index;
                continue;
            }
            if (!ivp_c2000_define_add_f32(&builder, g_signals[index].id,
                                          g_signals[index].key,
                                          TelemetryKeyLength(g_signals[index].key))) {
                break;
            }
            ++index;
        }
        if (index == before) return;
        SendFrame(2U, payload, (uint16_t)builder.len);
    }
    g_define_pending = false;
}

static void SendData(void) {
    uint16_t index = 0;
    while (index < RTE_TELEMETRY_MAX_SIGNALS) {
        uint16_t payload[RTE_TELEMETRY_PAYLOAD_CAP];
        ivp_c2000_builder_t builder;
        uint16_t before;
        ivp_c2000_data_begin(&builder, payload, RTE_TELEMETRY_PAYLOAD_CAP);
        before = index;
        while (index < RTE_TELEMETRY_MAX_SIGNALS) {
            if (!g_signals[index].used) {
                ++index;
                continue;
            }
            if (!ivp_c2000_data_add_f32(&builder, g_signals[index].id,
                                        g_signals[index].value)) {
                break;
            }
            ++index;
        }
        if (index == before) return;
        if (builder.len > 1U) SendFrame(1U, payload, (uint16_t)builder.len);
    }
}

void RteTelemetryInit(void) {
    GPIO_setMasterCore(DEVICE_GPIO_PIN_SCIRXDA, GPIO_CORE_CPU1);
    GPIO_setPinConfig(DEVICE_GPIO_CFG_SCIRXDA);
    GPIO_setDirectionMode(DEVICE_GPIO_PIN_SCIRXDA, GPIO_DIR_MODE_IN);
    GPIO_setPadConfig(DEVICE_GPIO_PIN_SCIRXDA, GPIO_PIN_TYPE_STD);
    GPIO_setQualificationMode(DEVICE_GPIO_PIN_SCIRXDA, GPIO_QUAL_ASYNC);
    GPIO_setMasterCore(DEVICE_GPIO_PIN_SCITXDA, GPIO_CORE_CPU1);
    GPIO_setPinConfig(DEVICE_GPIO_CFG_SCITXDA);
    GPIO_setDirectionMode(DEVICE_GPIO_PIN_SCITXDA, GPIO_DIR_MODE_OUT);
    GPIO_setPadConfig(DEVICE_GPIO_PIN_SCITXDA, GPIO_PIN_TYPE_STD);
    GPIO_setQualificationMode(DEVICE_GPIO_PIN_SCITXDA, GPIO_QUAL_ASYNC);

    SCI_performSoftwareReset(SCIA_BASE);
    SCI_setConfig(SCIA_BASE, DEVICE_LSPCLK_FREQ, 115200UL,
                  SCI_CONFIG_WLEN_8 | SCI_CONFIG_STOP_ONE | SCI_CONFIG_PAR_NONE);
    SCI_resetChannels(SCIA_BASE);
    SCI_resetRxFIFO(SCIA_BASE);
    SCI_resetTxFIFO(SCIA_BASE);
    SCI_clearInterruptStatus(SCIA_BASE, SCI_INT_TXFF | SCI_INT_RXFF);
    SCI_enableFIFO(SCIA_BASE);
    SCI_enableModule(SCIA_BASE);
    SCI_performSoftwareReset(SCIA_BASE);
    g_define_pending = true;
}

void RteTelemetryLog(const char* key, float value) {
    uint16_t i;
    if (!key || key[0] == '\0') return;
    for (i = 0; i < RTE_TELEMETRY_MAX_SIGNALS; ++i) {
        if (g_signals[i].used && TelemetryKeyEquals(g_signals[i].key, key)) {
            g_signals[i].value = value;
            return;
        }
    }
    for (i = 0; i < RTE_TELEMETRY_MAX_SIGNALS; ++i) {
        if (!g_signals[i].used) {
            g_signals[i].used = true;
            g_signals[i].id = i + 1U;
            g_signals[i].value = value;
            TelemetryKeyCopy(g_signals[i].key, key);
            g_define_pending = true;
            return;
        }
    }
}

void RteTelemetryPublish(void) {
    ++g_publish_count;
    if (g_define_pending || g_publish_count >= 50U) {
        SendDefinitions();
        g_publish_count = 0U;
    }
    SendData();
}
