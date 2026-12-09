#include "platform_api.h"

#include "board.h"
#include "external_mode.h"
#include "telemetry.h"
#include "driverlib.h"

static volatile bool g_critical_fault;
static float g_domain_dt = 1.0f / (float)RTE_C2000_APP_LOOP_HZ;

struct ConfigEntry {
    char key[33];
    float value;
    bool used;
};

static ConfigEntry g_configs[32];

static bool KeyEquals(const char* left, const char* right) {
    uint16_t i = 0;
    while (left[i] != '\0' && right[i] != '\0') {
        if (left[i] != right[i]) return false;
        ++i;
    }
    return left[i] == right[i];
}

static void KeyCopy(char* destination, const char* source) {
    uint16_t i = 0;
    while (i < 32U && source[i] != '\0') {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static ConfigEntry* FindConfig(const char* key) {
    uint16_t i;
    if (!key) return 0;
    for (i = 0; i < 32U; ++i) {
        if (g_configs[i].used && KeyEquals(g_configs[i].key, key)) return &g_configs[i];
    }
    return 0;
}

void platform_pwm_set(float du, float dv, float dw) {
    if (!RteExternalControlActive()) {
        du = 0.0f;
        dv = 0.0f;
        dw = 0.0f;
    }
    RteBoardEpwmWrite(1U, 1U, du * 0.01f);
    RteBoardEpwmWrite(2U, 1U, dv * 0.01f);
    RteBoardEpwmWrite(3U, 1U, dw * 0.01f);
}

uint16_t platform_c2000_adc_read(uint16_t module, uint16_t channel) {
    return RteBoardAdcRead(module, channel);
}

float platform_c2000_adc_read_normalized(uint16_t module, uint16_t channel) {
    return (float)RteBoardAdcRead(module, channel) * (1.0f / 4095.0f);
}

void platform_c2000_dac_write(uint16_t channel, float normalized) {
    RteBoardDacWrite(channel, normalized);
}

void platform_c2000_epwm_write(uint16_t module, uint16_t output, float normalized) {
    RteBoardEpwmWrite(module, output,
                      RteExternalControlActive() ? normalized : 0.0f);
}

void platform_c2000_trace_capture(float v0, float v1, float v2, float v3) {
    RteExternalTraceCapture(v0, v1, v2, v3);
}

void platform_c2000_gpio_configure(uint16_t pin, bool output, bool pullup) {
    RteBoardGpioConfigure(pin, output, pullup);
}

bool platform_c2000_gpio_read(uint16_t pin) {
    return RteBoardGpioRead(pin);
}

void platform_c2000_gpio_write(uint16_t pin, bool value) {
    RteBoardGpioWrite(pin, value);
}

void platform_raise_fault(uint32_t source, uint16_t reason) {
    (void)source;
    (void)reason;
    g_critical_fault = true;
    RteExternalOnFault();
    RteBoardTripAllPwms();
}

bool platform_has_critical_fault(void) {
    return g_critical_fault;
}

void platform_critical_enter(void) {
    DINT;
}

void platform_critical_exit(void) {
    EINT;
}

float platform_config_load(const char* key, float default_value) {
    ConfigEntry* entry = FindConfig(key);
    uint16_t i;
    if (entry) return entry->value;
    for (i = 0; i < 32U; ++i) {
        if (!g_configs[i].used) {
            g_configs[i].used = true;
            g_configs[i].value = default_value;
            KeyCopy(g_configs[i].key, key);
            return default_value;
        }
    }
    return default_value;
}

void platform_config_set(const char* key, float value) {
    ConfigEntry* entry = FindConfig(key);
    if (!entry) {
        platform_config_load(key, value);
        entry = FindConfig(key);
    }
    if (entry) entry->value = value;
}

float platform_config_get(const char* key) {
    ConfigEntry* entry = FindConfig(key);
    return entry ? entry->value : 0.0f;
}

void platform_telemetry_log_f32(const char* key, float value) {
    RteTelemetryLog(key, value);
}

uint32_t platform_millis(void) {
    return RteBoardPwmTicks() / 20UL;
}

uint32_t platform_micros(void) {
    return RteBoardPwmTicks() * 50UL;
}

void platform_set_current_domain_dt(float dt_s) {
    g_domain_dt = dt_s;
}

float platform_get_current_domain_dt(void) {
    return g_domain_dt;
}
