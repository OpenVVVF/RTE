#include "platform_api.h"

#include <math.h>
#include <string.h>

#include "dac.h"
#include "gpio.h"
#include "interrupt.h"

namespace {

struct ConfigEntry {
    char key[32];
    float value;
    bool used;
};

ConfigEntry g_config[16];

float Clamp(float value, float low, float high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

int FindConfig(const char* key) {
    uint32_t i;
    if (key == 0) return -1;
    for (i = 0U; i < 16U; ++i) {
        if (g_config[i].used && strcmp(g_config[i].key, key) == 0) return (int)i;
    }
    return -1;
}

}  // namespace

void platform_pwm_set(float da, float db, float dc) {
    platform_pwm_set_6phase(da, db, dc, 0.0f, 0.0f, 0.0f);
}

void platform_pwm_set_6phase(float da, float db, float dc,
                             float dd, float de, float df) {
    const float duties[TI6PH_PHASE_COUNT] = {da, db, dc, dd, de, df};
    Board_pwmSetDuties(duties);
}

void platform_pwm_set_voltage_vector(float valpha, float vbeta, float vdc) {
    if (vdc <= 0.0f) {
        platform_pwm_set(0.0f, 0.0f, 0.0f);
        return;
    }
    const float a = vbeta;
    const float b = -0.5f * vbeta + 0.866025403784f * valpha;
    const float c = -0.5f * vbeta - 0.866025403784f * valpha;
    float maximum = a;
    float minimum = a;
    if (b > maximum) maximum = b;
    if (c > maximum) maximum = c;
    if (b < minimum) minimum = b;
    if (c < minimum) minimum = c;
    const float offset = 0.5f * (maximum + minimum);
    platform_pwm_set(50.0f + 100.0f * (a - offset) / vdc,
                     50.0f + 100.0f * (b - offset) / vdc,
                     50.0f + 100.0f * (c - offset) / vdc);
}

void platform_pwm_set_enabled(bool enabled) {
    Board_pwmSetEnabled(enabled);
}

bool platform_pwm_is_enabled(void) {
    return Board_pwmIsEnabled();
}

bool platform_get_phase_currents(float* ia, float* ib, float* ic) {
    float d, e, f;
    return platform_get_phase_currents_6phase(ia, ib, ic, &d, &e, &f);
}

bool platform_get_phase_currents_6phase(float* ia, float* ib, float* ic,
                                        float* id, float* ie, float* if_) {
    if (ia == 0 || ib == 0 || ic == 0 || id == 0 || ie == 0 || if_ == 0) return false;
    const bool valid = Board_adcScaled(TI6PH_ADC_IAS, ia) &&
                       Board_adcScaled(TI6PH_ADC_IBS, ib) &&
                       Board_adcScaled(TI6PH_ADC_ICS, ic) &&
                       Board_adcScaled(TI6PH_ADC_IDS, id) &&
                       Board_adcScaled(TI6PH_ADC_IES, ie);
    *if_ = -(*ia + *ib + *ic + *id + *ie);
    return valid;
}

bool platform_get_phase_adc_volts_6phase(float* ia, float* ib, float* ic,
                                         float* id, float* ie, float* if_) {
    if (ia == 0 || ib == 0 || ic == 0 || id == 0 || ie == 0 || if_ == 0 ||
        Board_adcSequence() == 0U) return false;
    *ia = Board_adcPinVolts(TI6PH_ADC_IAS);
    *ib = Board_adcPinVolts(TI6PH_ADC_IBS);
    *ic = Board_adcPinVolts(TI6PH_ADC_ICS);
    *id = Board_adcPinVolts(TI6PH_ADC_IDS);
    *ie = Board_adcPinVolts(TI6PH_ADC_IES);
    *if_ = 0.0f;
    return true;
}

bool platform_get_line_voltages(float* vab, float* vbc, float* vdc) {
    if (vab == 0 || vbc == 0 || vdc == 0) return false;
    return Board_adcScaled(TI6PH_ADC_VAB, vab) &&
           Board_adcScaled(TI6PH_ADC_VBC, vbc) &&
           Board_adcScaled(TI6PH_ADC_VDC, vdc);
}

uint16_t platform_adc_raw(Ti6PhAdcChannel channel) {
    return Board_adcRaw(channel);
}

float platform_adc_pin_volts(Ti6PhAdcChannel channel) {
    return Board_adcPinVolts(channel);
}

float platform_get_dc_link_voltage(void) {
    float value = 0.0f;
    return Board_adcScaled(TI6PH_ADC_VDC, &value) ? value : 0.0f;
}

float platform_get_dc_link_current(void) {
    return 0.0f;
}

float platform_get_dc_link_power(void) {
    return 0.0f;
}

float platform_phase_voltage_u(void) {
    float value = 0.0f;
    return Board_adcScaled(TI6PH_ADC_VAB, &value) ? value : 0.0f;
}

float platform_phase_voltage_v(void) {
    float value = 0.0f;
    return Board_adcScaled(TI6PH_ADC_VBC, &value) ? value : 0.0f;
}

float platform_phase_voltage_w(void) {
    return 0.0f;
}

bool platform_get_encoder_angle(float* angle_deg) {
    (void)angle_deg;
    return false;
}

float platform_get_encoder_angle_latest(void) { return 0.0f; }
float platform_get_motor_rpm(void) { return 0.0f; }
float platform_get_throttle_a(void) { return 0.0f; }
float platform_get_throttle_b(void) { return 0.0f; }
bool platform_get_throttle_valid(void) { return false; }
float platform_get_motor_temperature(void) { return 0.0f; }
float platform_get_inverter_temperature(uint8_t channel) { (void)channel; return 0.0f; }

bool platform_digital_read(uint8_t pin) {
    static const uint32_t inputs[5] = {58U, 124U, 59U, 61U, 123U};
    if (pin < 1U || pin > 5U) return false;
    return GPIO_readPin(inputs[pin - 1U]) != 0U;
}

void platform_digital_write(uint8_t pin, bool value) {
    static const uint32_t outputs[7] = {29U, 125U, 16U, 24U, 63U, 64U, 26U};
    if (pin < 1U || pin > 7U) return;
    GPIO_writePin(outputs[pin - 1U], value ? 1U : 0U);
}

void platform_dac_set(uint8_t channel, float volts) {
    if (channel > 1U) return;
    const float clamped = Clamp(volts, 0.0f, TI6PH_ADC_REFERENCE_VOLTS);
    const uint16_t counts = (uint16_t)(4095.0f * clamped / TI6PH_ADC_REFERENCE_VOLTS + 0.5f);
    DAC_setShadowValue(channel == 0U ? DACA_BASE : DACB_BASE, counts);
}

bool platform_can_send(uint8_t bus, uint32_t id, bool ext,
                       const uint8_t* data, uint8_t dlc) {
    (void)bus; (void)id; (void)ext; (void)data; (void)dlc;
    return false;
}

int platform_can_rx(uint8_t bus, uint32_t id, uint8_t* data, uint32_t* seq_out) {
    (void)bus; (void)id; (void)data;
    if (seq_out != 0) *seq_out = 0U;
    return -1;
}

void platform_raise_fault(uint32_t source, uint8_t reason) {
    (void)source;
    (void)reason;
    Board_raiseFault();
}

void platform_clear_faults(void) {
    Board_clearFault();
}

bool platform_has_critical_fault(void) {
    return Board_hasCriticalFault();
}

void platform_critical_enter(void) {
    Interrupt_disableGlobal();
}

void platform_critical_exit(void) {
    Interrupt_enableGlobal();
}

float platform_config_load(const char* key, float default_value) {
    if (key == 0) return default_value;
    const int existing = FindConfig(key);
    if (existing >= 0) return g_config[existing].value;
    uint32_t i;
    for (i = 0U; i < 16U; ++i) {
        if (!g_config[i].used) {
            strncpy(g_config[i].key, key, 31U);
            g_config[i].key[31] = '\0';
            g_config[i].value = default_value;
            g_config[i].used = true;
            return default_value;
        }
    }
    return default_value;
}

void platform_config_set(const char* key, float value) {
    if (key == 0) return;
    const int existing = FindConfig(key);
    if (existing >= 0) {
        g_config[existing].value = value;
        return;
    }
    platform_config_load(key, value);
}

float platform_config_get(const char* key) {
    const int existing = FindConfig(key);
    return existing >= 0 ? g_config[existing].value : 0.0f;
}

void platform_telemetry_log_f32(const char* key, float value) {
    (void)key;
    (void)value;
}

uint32_t platform_millis(void) {
    return Board_micros() / 1000U;
}

uint32_t platform_micros(void) {
    return Board_micros();
}
