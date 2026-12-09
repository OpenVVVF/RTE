#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "board_config.h"

enum Ti6PhAdcChannel {
    TI6PH_ADC_IAS = 0,
    TI6PH_ADC_IBS,
    TI6PH_ADC_ICS,
    TI6PH_ADC_IDS,
    TI6PH_ADC_IES,
    TI6PH_ADC_VAB,
    TI6PH_ADC_VBC,
    TI6PH_ADC_VDC,
    TI6PH_ADC_CHANNEL_COUNT
};

void Board_init(void);
void Board_enableInterrupts(void);
void Board_pwmSetDuties(const float duties[TI6PH_PHASE_COUNT]);
void Board_pwmSetEnabled(bool enabled);
bool Board_pwmIsEnabled(void);
void Board_raiseFault(void);
void Board_clearFault(void);
bool Board_hasCriticalFault(void);

uint16_t Board_adcRaw(Ti6PhAdcChannel channel);
float Board_adcPinVolts(Ti6PhAdcChannel channel);
bool Board_adcScaled(Ti6PhAdcChannel channel, float* value);
uint32_t Board_adcSequence(void);
uint32_t Board_micros(void);

void Board_onEpwmPeriod(void);
void Board_onAdcSample(void);
