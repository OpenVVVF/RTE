#include "board.h"

#include "driverlib.h"
extern "C" {
#include "device.h"
}

static const uint32_t kEpwmBases[12] = {
    EPWM1_BASE, EPWM2_BASE, EPWM3_BASE, EPWM4_BASE,
    EPWM5_BASE, EPWM6_BASE, EPWM7_BASE, EPWM8_BASE,
    EPWM9_BASE, EPWM10_BASE, EPWM11_BASE, EPWM12_BASE
};

static const uint32_t kAdcBases[4] = {
    ADCA_BASE, ADCB_BASE, ADCC_BASE, ADCD_BASE
};

static const uint32_t kAdcResultBases[4] = {
    ADCARESULT_BASE, ADCBRESULT_BASE, ADCCRESULT_BASE, ADCDRESULT_BASE
};

static const uint32_t kDacBases[3] = {DACA_BASE, DACB_BASE, DACC_BASE};

static const uint32_t kEpwmPinConfigs[24] = {
    GPIO_0_EPWM1A, GPIO_1_EPWM1B, GPIO_2_EPWM2A, GPIO_3_EPWM2B,
    GPIO_4_EPWM3A, GPIO_5_EPWM3B, GPIO_6_EPWM4A, GPIO_7_EPWM4B,
    GPIO_8_EPWM5A, GPIO_9_EPWM5B, GPIO_10_EPWM6A, GPIO_11_EPWM6B,
    GPIO_12_EPWM7A, GPIO_13_EPWM7B, GPIO_14_EPWM8A, GPIO_15_EPWM8B,
    GPIO_16_EPWM9A, GPIO_17_EPWM9B, GPIO_18_EPWM10A, GPIO_19_EPWM10B,
    GPIO_20_EPWM11A, GPIO_21_EPWM11B, GPIO_22_EPWM12A, GPIO_23_EPWM12B
};

static volatile uint16_t g_adc[4][16];
static volatile uint32_t g_pwm_ticks;

static float Clamp01(float value) {
    if (value < 0.0f) return 0.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

static void InitEpwmPins(void) {
    uint16_t pin;
    for (pin = 0; pin < 24U; ++pin) {
        GPIO_setMasterCore(pin, GPIO_CORE_CPU1);
        GPIO_setPinConfig(kEpwmPinConfigs[pin]);
        GPIO_setDirectionMode(pin, GPIO_DIR_MODE_OUT);
        GPIO_setPadConfig(pin, GPIO_PIN_TYPE_STD);
        GPIO_setQualificationMode(pin, GPIO_QUAL_SYNC);
    }
}

static void InitEpwmModule(uint16_t index) {
    const uint32_t base = kEpwmBases[index];
    EPWM_setTimeBasePeriod(base, RTE_C2000_PWM_PERIOD);
    EPWM_setPhaseShift(base, 0U);
    EPWM_setTimeBaseCounter(base, 0U);
    EPWM_setTimeBaseCounterMode(base, EPWM_COUNTER_MODE_UP_DOWN);
    EPWM_disablePhaseShiftLoad(base);
    EPWM_setClockPrescaler(base, EPWM_CLOCK_DIVIDER_1, EPWM_HSCLOCK_DIVIDER_1);

    EPWM_setCounterCompareShadowLoadMode(base, EPWM_COUNTER_COMPARE_A,
                                         EPWM_COMP_LOAD_ON_CNTR_ZERO);
    EPWM_setCounterCompareShadowLoadMode(base, EPWM_COUNTER_COMPARE_B,
                                         EPWM_COMP_LOAD_ON_CNTR_ZERO);
    EPWM_setCounterCompareValue(base, EPWM_COUNTER_COMPARE_A, RTE_C2000_PWM_PERIOD);
    EPWM_setCounterCompareValue(base, EPWM_COUNTER_COMPARE_B, RTE_C2000_PWM_PERIOD);

    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_HIGH,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_UP_CMPA);
    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_LOW,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_DOWN_CMPA);
    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_B, EPWM_AQ_OUTPUT_HIGH,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_UP_CMPB);
    EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_B, EPWM_AQ_OUTPUT_LOW,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_DOWN_CMPB);
    EPWM_setTripZoneAction(base, EPWM_TZ_ACTION_EVENT_TZA, EPWM_TZ_ACTION_LOW);
    EPWM_setTripZoneAction(base, EPWM_TZ_ACTION_EVENT_TZB, EPWM_TZ_ACTION_LOW);
}

static void InitAdc(void) {
    uint16_t module;
    uint16_t channel;
    for (module = 0; module < 4U; ++module) {
        const uint32_t base = kAdcBases[module];
        ADC_setPrescaler(base, ADC_CLK_DIV_4_0);
        ADC_setMode(base, ADC_RESOLUTION_12BIT, ADC_MODE_SINGLE_ENDED);
        ADC_setInterruptPulseMode(base, ADC_PULSE_END_OF_CONV);
        ADC_enableConverter(base);
    }
    DEVICE_DELAY_US(1000);

    for (module = 0; module < 4U; ++module) {
        for (channel = 0; channel < 16U; ++channel) {
            ADC_setupSOC(kAdcBases[module],
                         (ADC_SOCNumber)(ADC_SOC_NUMBER0 + channel),
                         ADC_TRIGGER_EPWM1_SOCA,
                         (ADC_Channel)(ADC_CH_ADCIN0 + channel), 15U);
            g_adc[module][channel] = 0U;
        }
    }
}

static void InitDac(void) {
    uint16_t channel;
    for (channel = 0; channel < 3U; ++channel) {
        DAC_setReferenceVoltage(kDacBases[channel], DAC_REF_ADC_VREFHI);
        DAC_setLoadMode(kDacBases[channel], DAC_LOAD_SYSCLK);
        DAC_setShadowValue(kDacBases[channel], 0U);
        DAC_enableOutput(kDacBases[channel]);
    }
}

extern "C" void RteBoardInit(void (*tim_isr)(void)) {
    uint16_t module;
    Device_initGPIO();
    Interrupt_initModule();
    Interrupt_initVectorTable();
    Interrupt_register(INT_EPWM1, tim_isr);

    InitEpwmPins();
    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);
    for (module = 0; module < 12U; ++module) InitEpwmModule(module);
    InitAdc();
    InitDac();

    EPWM_setADCTriggerSource(EPWM1_BASE, EPWM_SOC_A, EPWM_SOC_TBCTR_ZERO);
    EPWM_setADCTriggerEventPrescale(EPWM1_BASE, EPWM_SOC_A, 1U);
    EPWM_enableADCTrigger(EPWM1_BASE, EPWM_SOC_A);
    EPWM_setInterruptSource(EPWM1_BASE, EPWM_INT_TBCTR_PERIOD);
    EPWM_setInterruptEventCount(EPWM1_BASE, 1U);
    EPWM_clearEventTriggerInterruptFlag(EPWM1_BASE);
    EPWM_enableInterrupt(EPWM1_BASE);

    RteBoardGpioConfigure(31U, true, false);
    RteBoardGpioConfigure(34U, true, false);
    RteBoardGpioWrite(31U, true);
    RteBoardGpioWrite(34U, true);

    g_pwm_ticks = 0UL;
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);
    Interrupt_enable(INT_EPWM1);
}

void RteBoardLatchAdc(void) {
    uint16_t module;
    uint16_t channel;
    for (module = 0; module < 4U; ++module) {
        for (channel = 0; channel < 16U; ++channel) {
            g_adc[module][channel] = ADC_readResult(
                kAdcResultBases[module], (ADC_SOCNumber)(ADC_SOC_NUMBER0 + channel));
        }
    }
    ++g_pwm_ticks;
}

uint32_t RteBoardPwmTicks(void) {
    return g_pwm_ticks;
}

uint16_t RteBoardAdcRead(uint16_t module, uint16_t channel) {
    if (module >= 4U || channel >= 16U) return 0U;
    return g_adc[module][channel];
}

void RteBoardDacWrite(uint16_t channel, float normalized) {
    if (channel >= 3U) return;
    DAC_setShadowValue(kDacBases[channel],
                       (uint16_t)(Clamp01(normalized) * 4095.0f + 0.5f));
}

void RteBoardEpwmWrite(uint16_t module, uint16_t output, float normalized) {
    uint16_t compare;
    if (module < 1U || module > 12U || output > 2U) return;
    compare = (uint16_t)((1.0f - Clamp01(normalized)) *
                         (float)RTE_C2000_PWM_PERIOD + 0.5f);
    EPWM_setCounterCompareValue(kEpwmBases[module - 1U],
                                output == 2U ? EPWM_COUNTER_COMPARE_B
                                             : EPWM_COUNTER_COMPARE_A,
                                compare);
}

void RteBoardGpioConfigure(uint16_t pin, bool output, bool pullup) {
    if (pin > 169U || pin < 24U || pin == 42U || pin == 43U) return;
    GPIO_setMasterCore(pin, GPIO_CORE_CPU1);
    GPIO_setDirectionMode(pin, output ? GPIO_DIR_MODE_OUT : GPIO_DIR_MODE_IN);
    GPIO_setPadConfig(pin, pullup ? GPIO_PIN_TYPE_PULLUP : GPIO_PIN_TYPE_STD);
    GPIO_setQualificationMode(pin, output ? GPIO_QUAL_SYNC : GPIO_QUAL_3SAMPLE);
}

bool RteBoardGpioRead(uint16_t pin) {
    if (pin > 169U || pin == 42U || pin == 43U) return false;
    return GPIO_readPin(pin) != 0U;
}

void RteBoardGpioWrite(uint16_t pin, bool value) {
    if (pin > 169U || pin < 24U || pin == 42U || pin == 43U) return;
    GPIO_writePin(pin, value ? 1U : 0U);
}

void RteBoardTripAllPwms(void) {
    uint16_t module;
    for (module = 0; module < 12U; ++module) {
        EPWM_forceTripZoneEvent(kEpwmBases[module], EPWM_TZ_FORCE_EVENT_OST);
    }
}
