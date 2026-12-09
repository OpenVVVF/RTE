#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void platform_pwm_set(float du, float dv, float dw);
uint16_t platform_c2000_adc_read(uint16_t module, uint16_t channel);
float platform_c2000_adc_read_normalized(uint16_t module, uint16_t channel);
void platform_c2000_dac_write(uint16_t channel, float normalized);
void platform_c2000_epwm_write(uint16_t module, uint16_t output, float normalized);
void platform_c2000_trace_capture(float v0, float v1, float v2, float v3);
void platform_c2000_gpio_configure(uint16_t pin, bool output, bool pullup);
bool platform_c2000_gpio_read(uint16_t pin);
void platform_c2000_gpio_write(uint16_t pin, bool value);

void platform_raise_fault(uint32_t source, uint16_t reason);
bool platform_has_critical_fault(void);
void platform_critical_enter(void);
void platform_critical_exit(void);
float platform_config_load(const char* key, float default_value);
void platform_config_set(const char* key, float value);
float platform_config_get(const char* key);
void platform_telemetry_log_f32(const char* key, float value);
uint32_t platform_millis(void);
uint32_t platform_micros(void);
void platform_set_current_domain_dt(float dt_s);
float platform_get_current_domain_dt(void);

#ifdef __cplusplus
}
#endif
