#include "board.h"

#include "AppState.h"

#include "adc.h"
#include "dac.h"
#include "device.h"
#include "epwm.h"
#include "gpio.h"
#include "inc/hw_ints.h"
#include "interrupt.h"
#include "pin_map.h"
#include "sysctl.h"

namespace {

const uint32_t kEpwmBases[TI6PH_PHASE_COUNT] = {
    EPWM1_BASE, EPWM2_BASE, EPWM3_BASE, EPWM4_BASE, EPWM5_BASE, EPWM6_BASE
};

volatile uint16_t g_adcRaw[TI6PH_ADC_CHANNEL_COUNT];
volatile uint32_t g_adcSequence = 0U;
volatile uint32_t g_pwmTicks = 0U;
volatile bool g_pwmEnabled = false;
volatile bool g_criticalFault = false;

static __interrupt void Epwm1Isr(void) {
    Board_onEpwmPeriod();
    // RTE_EMIT: tim_isr step
    if (g_criticalFault) {
        Board_pwmSetEnabled(false);
    }
    EPWM_clearEventTriggerInterruptFlag(EPWM1_BASE);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP3);
}

static __interrupt void AdcA1Isr(void) {
    Board_onAdcSample();
    // RTE_EMIT: adc_isr step
    ADC_clearInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP1);
}

float ClampDuty(float duty) {
    if (duty < 0.0f) return 0.0f;
    if (duty > 100.0f) return 100.0f;
    return duty;
}

void ConfigureOutput(uint32_t pin) {
    GPIO_writePin(pin, 0U);
    GPIO_setDirectionMode(pin, GPIO_DIR_MODE_OUT);
    GPIO_setPadConfig(pin, GPIO_PIN_TYPE_STD);
}

void ConfigureInput(uint32_t pin) {
    GPIO_setDirectionMode(pin, GPIO_DIR_MODE_IN);
    GPIO_setPadConfig(pin, GPIO_PIN_TYPE_STD);
    GPIO_setQualificationMode(pin, GPIO_QUAL_6SAMPLE);
}

void ConfigureGpio(void) {
    const uint32_t pwmPinConfig[12] = {
        GPIO_0_EPWM1A, GPIO_1_EPWM1B,
        GPIO_2_EPWM2A, GPIO_3_EPWM2B,
        GPIO_4_EPWM3A, GPIO_5_EPWM3B,
        GPIO_6_EPWM4A, GPIO_7_EPWM4B,
        GPIO_8_EPWM5A, GPIO_9_EPWM5B,
        GPIO_10_EPWM6A, GPIO_11_EPWM6B
    };
    uint32_t i;
    for (i = 0U; i < 12U; ++i) {
        GPIO_setPinConfig(pwmPinConfig[i]);
    }

    const uint32_t faultInputs[5] = {58U, 124U, 59U, 61U, 123U};
    for (i = 0U; i < 5U; ++i) {
        ConfigureInput(faultInputs[i]);
    }
    const uint32_t idInputs[4] = {14U, 15U, 25U, 27U};
    for (i = 0U; i < 4U; ++i) {
        ConfigureInput(idInputs[i]);
    }

    const uint32_t outputs[7] = {29U, 125U, 16U, 24U, 63U, 64U, 26U};
    for (i = 0U; i < 7U; ++i) {
        ConfigureOutput(outputs[i]);
    }
}

void ConfigurePwm(void) {
    SysCtl_setEPWMClockDivider(SYSCTL_EPWMCLK_DIV_1);
    uint32_t i;
    for (i = 0U; i < TI6PH_PHASE_COUNT; ++i) {
        SysCtl_enablePeripheral((SysCtl_PeripheralPCLOCKCR)(SYSCTL_PERIPH_CLK_EPWM1 + (i << 8)));
    }

    const uint16_t period = (uint16_t)(TI6PH_SYSCLK_FREQUENCY_HZ / (2U * TI6PH_PWM_FREQUENCY_HZ));
    for (i = 0U; i < TI6PH_PHASE_COUNT; ++i) {
        const uint32_t base = kEpwmBases[i];
        EPWM_setTimeBaseCounterMode(base, EPWM_COUNTER_MODE_UP_DOWN);
        EPWM_setClockPrescaler(base, EPWM_CLOCK_DIVIDER_1, EPWM_HSCLOCK_DIVIDER_1);
        EPWM_setTimeBasePeriod(base, period);
        EPWM_setTimeBaseCounter(base, 0U);
        EPWM_setPhaseShift(base, 0U);
        EPWM_setCountModeAfterSync(base, EPWM_COUNT_MODE_UP_AFTER_SYNC);
        if (i == 0U) {
            EPWM_disablePhaseShiftLoad(base);
            EPWM_setSyncOutPulseMode(base, EPWM_SYNC_OUT_PULSE_ON_COUNTER_ZERO);
        } else {
            EPWM_enablePhaseShiftLoad(base);
            EPWM_setSyncOutPulseMode(base, EPWM_SYNC_OUT_PULSE_ON_EPWMxSYNCIN);
        }

        EPWM_setCounterCompareShadowLoadMode(base, EPWM_COUNTER_COMPARE_A,
                                             EPWM_COMP_LOAD_ON_CNTR_ZERO);
        EPWM_setCounterCompareValue(base, EPWM_COUNTER_COMPARE_A, period);
        EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_LOW,
                                      EPWM_AQ_OUTPUT_ON_TIMEBASE_ZERO);
        EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_HIGH,
                                      EPWM_AQ_OUTPUT_ON_TIMEBASE_UP_CMPA);
        EPWM_setActionQualifierAction(base, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_LOW,
                                      EPWM_AQ_OUTPUT_ON_TIMEBASE_DOWN_CMPA);

        EPWM_setRisingEdgeDeadBandDelayInput(base, EPWM_DB_INPUT_EPWMA);
        EPWM_setFallingEdgeDeadBandDelayInput(base, EPWM_DB_INPUT_EPWMA);
        EPWM_setDeadBandDelayPolarity(base, EPWM_DB_RED,
                                      EPWM_DB_POLARITY_ACTIVE_HIGH);
        EPWM_setDeadBandDelayPolarity(base, EPWM_DB_FED,
                                      EPWM_DB_POLARITY_ACTIVE_LOW);
        EPWM_setRisingEdgeDelayCount(base, TI6PH_PWM_DEADBAND_CYCLES);
        EPWM_setFallingEdgeDelayCount(base, TI6PH_PWM_DEADBAND_CYCLES);
        EPWM_setDeadBandDelayMode(base, EPWM_DB_RED, true);
        EPWM_setDeadBandDelayMode(base, EPWM_DB_FED, true);

        EPWM_setActionQualifierContSWForceShadowMode(base, EPWM_AQ_SW_IMMEDIATE_LOAD);
        EPWM_setActionQualifierContSWForceAction(base, EPWM_AQ_OUTPUT_A,
                                                 EPWM_AQ_SW_OUTPUT_LOW);
        EPWM_setActionQualifierContSWForceAction(base, EPWM_AQ_OUTPUT_B,
                                                 EPWM_AQ_SW_OUTPUT_LOW);
    }

    EPWM_setInterruptSource(EPWM1_BASE, EPWM_INT_TBCTR_ZERO);
    EPWM_setInterruptEventCount(EPWM1_BASE, 1U);
    EPWM_clearEventTriggerInterruptFlag(EPWM1_BASE);
    EPWM_enableInterrupt(EPWM1_BASE);
    Interrupt_register(INT_EPWM1, &Epwm1Isr);

    EPWM_setADCTriggerSource(EPWM1_BASE, EPWM_SOC_A, EPWM_SOC_TBCTR_ZERO);
    EPWM_setADCTriggerEventPrescale(EPWM1_BASE, EPWM_SOC_A, 1U);
    EPWM_clearADCTriggerFlag(EPWM1_BASE, EPWM_SOC_A);
    EPWM_enableADCTrigger(EPWM1_BASE, EPWM_SOC_A);
}

void ConfigureAdcModule(uint32_t base) {
    ADC_setPrescaler(base, ADC_CLK_DIV_4_0);
    ADC_setInterruptPulseMode(base, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(base);
}

void ConfigureAdc(void) {
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_ADCA);
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_ADCB);
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_ADCC);
    ConfigureAdcModule(ADCA_BASE);
    ConfigureAdcModule(ADCB_BASE);
    ConfigureAdcModule(ADCC_BASE);
    DEVICE_DELAY_US(1000U);

    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN3, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN5, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER2, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN15, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCB_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN3, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCB_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN5, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCC_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN3, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCC_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN4, TI6PH_ADC_ACQUISITION_CYCLES);
    ADC_setupSOC(ADCC_BASE, ADC_SOC_NUMBER2, ADC_TRIGGER_EPWM1_SOCA,
                 ADC_CH_ADCIN5, TI6PH_ADC_ACQUISITION_CYCLES);

    ADC_setInterruptSource(ADCA_BASE, ADC_INT_NUMBER1, ADC_SOC_NUMBER2);
    ADC_enableInterrupt(ADCA_BASE, ADC_INT_NUMBER1);
    ADC_clearInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1);
    Interrupt_register(INT_ADCA1, &AdcA1Isr);
}

void ConfigureDac(void) {
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_DACA);
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_DACB);
    DAC_setReferenceVoltage(DACA_BASE, DAC_REF_ADC_VREFHI);
    DAC_setReferenceVoltage(DACB_BASE, DAC_REF_ADC_VREFHI);
    DAC_setShadowValue(DACA_BASE, 0U);
    DAC_setShadowValue(DACB_BASE, 0U);
    DAC_enableOutput(DACA_BASE);
    DAC_enableOutput(DACB_BASE);
}

}  // namespace

void Board_init(void) {
    const bool clockReady = SysCtl_setClock(SYSCTL_OSCSRC_XTAL |
                                            SYSCTL_IMULT(40) |
                                            SYSCTL_FMULT_NONE |
                                            SYSCTL_SYSDIV(2) |
                                            SYSCTL_PLL_ENABLE);
    if (!clockReady) {
        Board_raiseFault();
    }
    Interrupt_initModule();
    Interrupt_initVectorTable();
    ConfigureGpio();
    ConfigureDac();
    ConfigureAdc();
    ConfigurePwm();
}

void Board_enableInterrupts(void) {
    Interrupt_enable(INT_EPWM1);
    Interrupt_enable(INT_ADCA1);
    EINT;
    ERTM;
}

void Board_pwmSetDuties(const float duties[TI6PH_PHASE_COUNT]) {
    const uint16_t period = EPWM_getTimeBasePeriod(EPWM1_BASE);
    uint32_t i;
    for (i = 0U; i < TI6PH_PHASE_COUNT; ++i) {
        const float fraction = ClampDuty(duties[i]) * 0.01f;
        const uint16_t compare = (uint16_t)((float)period * (1.0f - fraction) + 0.5f);
        EPWM_setCounterCompareValue(kEpwmBases[i], EPWM_COUNTER_COMPARE_A, compare);
    }
}

void Board_pwmSetEnabled(bool enabled) {
    const bool enableOutputs = enabled && !g_criticalFault;
    uint32_t i;
    for (i = 0U; i < TI6PH_PHASE_COUNT; ++i) {
        const EPWM_ActionQualifierSWOutput action = enableOutputs
            ? EPWM_AQ_SW_DISABLED : EPWM_AQ_SW_OUTPUT_LOW;
        EPWM_setActionQualifierContSWForceAction(kEpwmBases[i], EPWM_AQ_OUTPUT_A, action);
        EPWM_setActionQualifierContSWForceAction(kEpwmBases[i], EPWM_AQ_OUTPUT_B, action);
    }
    g_pwmEnabled = enableOutputs;
}

bool Board_pwmIsEnabled(void) {
    return g_pwmEnabled;
}

void Board_raiseFault(void) {
    g_criticalFault = true;
    Board_pwmSetEnabled(false);
}

void Board_clearFault(void) {
    Board_pwmSetEnabled(false);
    g_criticalFault = false;
}

bool Board_hasCriticalFault(void) {
    return g_criticalFault;
}

uint16_t Board_adcRaw(Ti6PhAdcChannel channel) {
    if (channel < 0 || channel >= TI6PH_ADC_CHANNEL_COUNT) return 0U;
    return g_adcRaw[channel];
}

float Board_adcPinVolts(Ti6PhAdcChannel channel) {
    return ((float)Board_adcRaw(channel) * TI6PH_ADC_REFERENCE_VOLTS) /
           TI6PH_ADC_FULL_SCALE_COUNTS;
}

bool Board_adcScaled(Ti6PhAdcChannel channel, float* value) {
    float scale = 0.0f;
    float offset = 0.0f;
    if (value == 0) return false;
    switch (channel) {
        case TI6PH_ADC_IAS:
            scale = TI6PH_CURRENT_A_PER_VOLT_IAS; offset = TI6PH_CURRENT_OFFSET_VOLTS_IAS; break;
        case TI6PH_ADC_IBS:
            scale = TI6PH_CURRENT_A_PER_VOLT_IBS; offset = TI6PH_CURRENT_OFFSET_VOLTS_IBS; break;
        case TI6PH_ADC_ICS:
            scale = TI6PH_CURRENT_A_PER_VOLT_ICS; offset = TI6PH_CURRENT_OFFSET_VOLTS_ICS; break;
        case TI6PH_ADC_IDS:
            scale = TI6PH_CURRENT_A_PER_VOLT_IDS; offset = TI6PH_CURRENT_OFFSET_VOLTS_IDS; break;
        case TI6PH_ADC_IES:
            scale = TI6PH_CURRENT_A_PER_VOLT_IES; offset = TI6PH_CURRENT_OFFSET_VOLTS_IES; break;
        case TI6PH_ADC_VAB:
            scale = TI6PH_VOLTAGE_V_PER_VOLT_VAB; offset = TI6PH_VOLTAGE_OFFSET_VOLTS_VAB; break;
        case TI6PH_ADC_VBC:
            scale = TI6PH_VOLTAGE_V_PER_VOLT_VBC; offset = TI6PH_VOLTAGE_OFFSET_VOLTS_VBC; break;
        case TI6PH_ADC_VDC:
            scale = TI6PH_VOLTAGE_V_PER_VOLT_VDC; offset = TI6PH_VOLTAGE_OFFSET_VOLTS_VDC; break;
        default:
            return false;
    }
    if (scale == 0.0f) return false;
    *value = (Board_adcPinVolts(channel) - offset) * scale;
    return true;
}

uint32_t Board_adcSequence(void) {
    return g_adcSequence;
}

uint32_t Board_micros(void) {
    return g_pwmTicks * (1000000U / TI6PH_PWM_FREQUENCY_HZ);
}

void Board_onEpwmPeriod(void) {
    ++g_pwmTicks;
}

void Board_onAdcSample(void) {
    g_adcRaw[TI6PH_ADC_VBC] = (uint16_t)ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER0);
    g_adcRaw[TI6PH_ADC_IAS] = (uint16_t)ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER1);
    g_adcRaw[TI6PH_ADC_IES] = (uint16_t)ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER2);
    g_adcRaw[TI6PH_ADC_VDC] = (uint16_t)ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER0);
    g_adcRaw[TI6PH_ADC_ICS] = (uint16_t)ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER1);
    g_adcRaw[TI6PH_ADC_VAB] = (uint16_t)ADC_readResult(ADCCRESULT_BASE, ADC_SOC_NUMBER0);
    g_adcRaw[TI6PH_ADC_IDS] = (uint16_t)ADC_readResult(ADCCRESULT_BASE, ADC_SOC_NUMBER1);
    g_adcRaw[TI6PH_ADC_IBS] = (uint16_t)ADC_readResult(ADCCRESULT_BASE, ADC_SOC_NUMBER2);
    ++g_adcSequence;
}
