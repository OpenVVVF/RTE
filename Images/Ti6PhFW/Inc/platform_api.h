#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef RTE_C2000_CPP03
typedef uint_least8_t uint8_t;
#endif

#include "board.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Duties are percentages [0, 100]. Updating duties never enables the gates. */
void platform_pwm_set(float da, float db, float dc);
void platform_pwm_set_6phase(float da, float db, float dc,
                             float dd, float de, float df);
void platform_pwm_set_voltage_vector(float valpha, float vbeta, float vdc);
void platform_pwm_set_enabled(bool enabled);
bool platform_pwm_is_enabled(void);

bool platform_get_phase_currents(float* ia, float* ib, float* ic);
bool platform_get_phase_currents_6phase(float* ia, float* ib, float* ic,
                                        float* id, float* ie, float* if_);
bool platform_get_phase_adc_volts_6phase(float* ia, float* ib, float* ic,
                                         float* id, float* ie, float* if_);
bool platform_get_line_voltages(float* vab, float* vbc, float* vdc);
uint16_t platform_adc_raw(Ti6PhAdcChannel channel);
float platform_adc_pin_volts(Ti6PhAdcChannel channel);

float platform_get_dc_link_voltage(void);
float platform_get_dc_link_current(void);
float platform_get_dc_link_power(void);
float platform_phase_voltage_u(void);
float platform_phase_voltage_v(void);
float platform_phase_voltage_w(void);

bool platform_get_encoder_angle(float* angle_deg);
float platform_get_encoder_angle_latest(void);
float platform_get_motor_rpm(void);
float platform_get_throttle_a(void);
float platform_get_throttle_b(void);
bool platform_get_throttle_valid(void);
float platform_get_motor_temperature(void);
float platform_get_inverter_temperature(uint8_t channel);

/* Inputs 1..5 are Fault A..E. Outputs 1..4 are Precharge, Vout, Vin-, Vin+;
 * outputs 5..7 are fault LEDs 0..2. Fault F, ID2, and ID3 are not named in the
 * supplied schematic crop and are deliberately not mapped. */
bool platform_digital_read(uint8_t pin);
void platform_digital_write(uint8_t pin, bool value);
void platform_dac_set(uint8_t channel, float volts);

bool platform_can_send(uint8_t bus, uint32_t id, bool ext,
                       const uint8_t* data, uint8_t dlc);
int platform_can_rx(uint8_t bus, uint32_t id, uint8_t* data, uint32_t* seq_out);

void platform_raise_fault(uint32_t source, uint8_t reason);
void platform_clear_faults(void);
bool platform_has_critical_fault(void);
void platform_critical_enter(void);
void platform_critical_exit(void);

/* Volatile RAM configuration on this base image; there is no storage device in
 * the supplied schematic. */
float platform_config_load(const char* key, float default_value);
void platform_config_set(const char* key, float value);
float platform_config_get(const char* key);

/* Communication pins are not present in the supplied schematic crop. */
void platform_telemetry_log_f32(const char* key, float value);

uint32_t platform_millis(void);
uint32_t platform_micros(void);

#ifdef __cplusplus
}
#endif
