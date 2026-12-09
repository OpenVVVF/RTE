#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RTE_C2000_SYSCLK_HZ 200000000UL
#define RTE_C2000_PWM_HZ 20000UL
#define RTE_C2000_PWM_PERIOD 5000U
#define RTE_C2000_APP_LOOP_HZ 1000UL

void RteBoardInit(void (*tim_isr)(void));
void RteBoardLatchAdc(void);
uint32_t RteBoardPwmTicks(void);
uint16_t RteBoardAdcRead(uint16_t module, uint16_t channel);
void RteBoardDacWrite(uint16_t channel, float normalized);
void RteBoardEpwmWrite(uint16_t module, uint16_t output, float normalized);
void RteBoardGpioConfigure(uint16_t pin, bool output, bool pullup);
bool RteBoardGpioRead(uint16_t pin);
void RteBoardGpioWrite(uint16_t pin, bool value);
void RteBoardTripAllPwms(void);

#ifdef __cplusplus
}
#endif
