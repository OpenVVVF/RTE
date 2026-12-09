#include "telemetry.h"

#include "board.h"
#include "driverlib.h"
extern "C" {
#include "device.h"
}
#include "inverter_protocol/c2000_wire.h"

#define RTE_TELEMETRY_MAX_SIGNALS 32U
#define RTE_TELEMETRY_MAX_STRINGS 8U
#define RTE_TELEMETRY_PAYLOAD_CAP 240U
#define RTE_TELEMETRY_TX_CAP 4096U
#define RTE_TELEMETRY_TX_MASK (RTE_TELEMETRY_TX_CAP - 1U)
#define RTE_TELEMETRY_CONSOLE_CAP 16U
#define RTE_TELEMETRY_CONSOLE_LINE 96U

struct TelemetrySignal {
    char key[33];
    float value;
    uint16_t id;
    bool used;
    bool subscribed;
};

struct TelemetryString {
    char key[33];
    const char* value;
    uint16_t id;
    bool used;
    bool dirty;
};

static TelemetrySignal g_signals[RTE_TELEMETRY_MAX_SIGNALS];
static TelemetryString g_strings[RTE_TELEMETRY_MAX_STRINGS];
static char g_console[RTE_TELEMETRY_CONSOLE_CAP][RTE_TELEMETRY_CONSOLE_LINE];
static volatile uint16_t g_console_head;
static volatile uint16_t g_console_tail;
static volatile uint16_t g_tx_head;
static volatile uint16_t g_tx_tail;
static uint16_t g_tx_buffer[RTE_TELEMETRY_TX_CAP];
static volatile uint32_t g_dropped_frames;
static bool g_scope_default = true;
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

static uint16_t TelemetryStringLength(const char* value) {
    uint16_t len = 0;
    while (len < 2048U && value[len] != '\0') ++len;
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

static bool QueueFrame(const uint16_t* encoded, size_t encoded_len) {
    const size_t needed = encoded_len + 1U;
    const uint16_t used = (uint16_t)((g_tx_head - g_tx_tail) & RTE_TELEMETRY_TX_MASK);
    const uint16_t available = RTE_TELEMETRY_TX_CAP - 1U - used;
    size_t i;
    bool ok = false;
    DINT;
    if (available >= needed) {
        for (i = 0; i < encoded_len; ++i) {
            g_tx_buffer[g_tx_head] = encoded[i];
            g_tx_head = (g_tx_head + 1U) & RTE_TELEMETRY_TX_MASK;
        }
        g_tx_buffer[g_tx_head] = 0U;
        g_tx_head = (g_tx_head + 1U) & RTE_TELEMETRY_TX_MASK;
        SCI_enableInterrupt(SCIA_BASE, SCI_INT_TXFF);
        ok = true;
    } else {
        ++g_dropped_frames;
    }
    EINT;
    return ok;
}

__interrupt void RteSciaTxIsr(void) {
    while (g_tx_tail != g_tx_head && SCI_getTxFIFOStatus(SCIA_BASE) != SCI_FIFO_TX16) {
        SCI_writeCharNonBlocking(SCIA_BASE, g_tx_buffer[g_tx_tail]);
        g_tx_tail = (g_tx_tail + 1U) & RTE_TELEMETRY_TX_MASK;
    }
    if (g_tx_tail == g_tx_head) SCI_disableInterrupt(SCIA_BASE, SCI_INT_TXFF);
    SCI_clearInterruptStatus(SCIA_BASE, SCI_INT_TXFF);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP9);
}

static bool SendFrame(uint16_t msg_type, const uint16_t* payload, uint16_t payload_len) {
    uint16_t packet[RTE_TELEMETRY_PAYLOAD_CAP + 18U];
    uint16_t encoded[RTE_TELEMETRY_PAYLOAD_CAP + 21U];
    const size_t packet_len = ivp_c2000_packet_encode(
        msg_type, g_sequence++, RteBoardPwmTicks() * 50UL,
        payload, payload_len, packet, RTE_TELEMETRY_PAYLOAD_CAP + 18U);
    size_t encoded_len;
    if (packet_len == 0U) return false;
    encoded_len = ivp_c2000_cobs_encode(packet, packet_len, encoded,
                                        RTE_TELEMETRY_PAYLOAD_CAP + 21U);
    return encoded_len > 0U && QueueFrame(encoded, encoded_len);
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
                                          TelemetryKeyLength(g_signals[index].key)))
                break;
            ++index;
        }
        if (index == before) return;
        SendFrame(2U, payload, (uint16_t)builder.len);
    }

    index = 0;
    while (index < RTE_TELEMETRY_MAX_STRINGS) {
        uint16_t payload[RTE_TELEMETRY_PAYLOAD_CAP];
        ivp_c2000_builder_t builder;
        uint16_t before;
        ivp_c2000_define_begin(&builder, payload, RTE_TELEMETRY_PAYLOAD_CAP);
        before = index;
        while (index < RTE_TELEMETRY_MAX_STRINGS) {
            if (!g_strings[index].used) {
                ++index;
                continue;
            }
            if (!ivp_c2000_define_add_str(&builder, g_strings[index].id,
                                          g_strings[index].key,
                                          TelemetryKeyLength(g_strings[index].key)))
                break;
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
            if (!g_signals[index].subscribed) {
                ++index;
                continue;
            }
            if (!ivp_c2000_data_add_f32(&builder, g_signals[index].id,
                                        g_signals[index].value))
                break;
            ++index;
        }
        if (index == before) return;
        if (builder.len > 1U) SendFrame(1U, payload, (uint16_t)builder.len);
    }
}

static void SendStrings(void) {
    uint16_t index;
    for (index = 0; index < RTE_TELEMETRY_MAX_STRINGS; ++index) {
        uint16_t offset = 0;
        uint16_t len;
        if (!g_strings[index].used || !g_strings[index].dirty) continue;
        len = TelemetryStringLength(g_strings[index].value);
        do {
            uint16_t payload[64];
            ivp_c2000_builder_t builder;
            uint16_t chunk = len - offset;
            uint16_t flags = 0U;
            if (chunk > 48U) chunk = 48U;
            if (offset == 0U) flags |= 1U;
            if (offset + chunk >= len) flags |= 2U;
            ivp_c2000_data_begin(&builder, payload, 64U);
            if (!ivp_c2000_data_add_str_frag(&builder, g_strings[index].id, flags,
                                             g_strings[index].value + offset, chunk) ||
                !SendFrame(1U, payload, (uint16_t)builder.len))
                return;
            offset += chunk;
        } while (offset < len);
        g_strings[index].dirty = false;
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

    Interrupt_register(INT_SCIA_TX, &RteSciaTxIsr);
    SCI_performSoftwareReset(SCIA_BASE);
    // Divider 6 yields 892857 baud. Requesting 921600 floors to divider 5,
    // which is 13% fast and unusable; the lower rate has a 3.1% host mismatch.
    SCI_setConfig(SCIA_BASE, DEVICE_LSPCLK_FREQ, 890000UL,
                  SCI_CONFIG_WLEN_8 | SCI_CONFIG_STOP_ONE | SCI_CONFIG_PAR_NONE);
    SCI_resetChannels(SCIA_BASE);
    SCI_resetRxFIFO(SCIA_BASE);
    SCI_resetTxFIFO(SCIA_BASE);
    SCI_clearInterruptStatus(SCIA_BASE, SCI_INT_TXFF | SCI_INT_RXFF);
    SCI_enableFIFO(SCIA_BASE);
    SCI_setFIFOInterruptLevel(SCIA_BASE, SCI_FIFO_TX2, SCI_FIFO_RX2);
    SCI_enableModule(SCIA_BASE);
    SCI_performSoftwareReset(SCIA_BASE);
    SCI_disableInterrupt(SCIA_BASE, SCI_INT_TXFF);
    Interrupt_enable(INT_SCIA_TX);
    g_define_pending = true;
    RteTelemetryLogString("print", "");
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
            g_signals[i].id = i + 1U;
            g_signals[i].value = value;
            g_signals[i].subscribed = g_scope_default;
            TelemetryKeyCopy(g_signals[i].key, key);
            g_signals[i].used = true;
            g_define_pending = true;
            return;
        }
    }
}

void RteTelemetryLogString(const char* key, const char* value) {
    uint16_t i;
    if (!key || !value || key[0] == '\0') return;
    for (i = 0; i < RTE_TELEMETRY_MAX_STRINGS; ++i) {
        if (g_strings[i].used && TelemetryKeyEquals(g_strings[i].key, key)) {
            g_strings[i].value = value;
            g_strings[i].dirty = true;
            return;
        }
    }
    for (i = 0; i < RTE_TELEMETRY_MAX_STRINGS; ++i) {
        if (!g_strings[i].used) {
            g_strings[i].id = RTE_TELEMETRY_MAX_SIGNALS + i + 1U;
            g_strings[i].value = value;
            g_strings[i].dirty = true;
            TelemetryKeyCopy(g_strings[i].key, key);
            g_strings[i].used = true;
            g_define_pending = true;
            return;
        }
    }
}

void RteTelemetryPrint(const char* text) {
    const uint16_t next = (g_console_head + 1U) % RTE_TELEMETRY_CONSOLE_CAP;
    uint16_t i = 0;
    if (next == g_console_tail) {
        ++g_dropped_frames;
        return;
    }
    while (i < RTE_TELEMETRY_CONSOLE_LINE - 1U && text[i] != '\0') {
        g_console[g_console_head][i] = text[i];
        ++i;
    }
    g_console[g_console_head][i] = '\0';
    g_console_head = next;
}

void RteTelemetryScopeAll(bool subscribed) {
    uint16_t i;
    g_scope_default = subscribed;
    for (i = 0; i < RTE_TELEMETRY_MAX_SIGNALS; ++i)
        g_signals[i].subscribed = subscribed;
}

void RteTelemetryScopeSet(const char* key, bool subscribed) {
    uint16_t i;
    for (i = 0; i < RTE_TELEMETRY_MAX_SIGNALS; ++i) {
        if (g_signals[i].used && TelemetryKeyEquals(g_signals[i].key, key)) {
            g_signals[i].subscribed = subscribed;
            return;
        }
    }
}

void RteTelemetryScopeList(void) {
    uint16_t i;
    for (i = 0; i < RTE_TELEMETRY_MAX_SIGNALS; ++i)
        if (g_signals[i].used && g_signals[i].subscribed)
            RteTelemetryPrint(g_signals[i].key);
}

uint32_t RteTelemetryDroppedFrames(void) {
    return g_dropped_frames;
}

void RteTelemetryPublish(void) {
    uint16_t print_index = RTE_TELEMETRY_MAX_STRINGS;
    ++g_publish_count;
    if (g_define_pending || g_publish_count >= 100U) {
        SendDefinitions();
        g_publish_count = 0U;
    }
    SendData();

    if (g_console_tail != g_console_head) {
        uint16_t i;
        for (i = 0; i < RTE_TELEMETRY_MAX_STRINGS; ++i) {
            if (g_strings[i].used && TelemetryKeyEquals(g_strings[i].key, "print")) {
                print_index = i;
                break;
            }
        }
        if (print_index == RTE_TELEMETRY_MAX_STRINGS) {
            RteTelemetryLogString("print", g_console[g_console_tail]);
            for (i = 0; i < RTE_TELEMETRY_MAX_STRINGS; ++i)
                if (g_strings[i].used && TelemetryKeyEquals(g_strings[i].key, "print"))
                    print_index = i;
        } else if (!g_strings[print_index].dirty) {
            g_strings[print_index].value = g_console[g_console_tail];
            g_strings[print_index].dirty = true;
        }
    }
    SendStrings();
    if (print_index < RTE_TELEMETRY_MAX_STRINGS && !g_strings[print_index].dirty)
        g_console_tail = (g_console_tail + 1U) % RTE_TELEMETRY_CONSOLE_CAP;
}
