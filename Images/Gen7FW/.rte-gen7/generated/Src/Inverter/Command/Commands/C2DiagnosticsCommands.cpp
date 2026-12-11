#include "Inverter/Command/CommandInterface.h"
#include "Inverter/Command/CommandContext.h"
#include "Inverter/Command/CommandManager.h"
#include "Inverter/Control/C2Diagnostics.h"
#include "Inverter/Control/C2SelfTest.h"
#include "Inverter/Control/ControlSupervisor.h"
#include "Inverter/Control/FaultManager.h"
#include "Inverter/Control/FocControlManager.h"
#include "Inverter/Control/OpenLoopController.h"
#include "Inverter/Drivers/GateDriver/gate_driver.h"
#include "Inverter/Drivers/PWM/pwm.h"
#include "Inverter/Drivers/Sensors/DcLinkCurrentSensor.h"
#include "Inverter/Drivers/Sensors/DcLinkVoltageSensor.h"
#include "Inverter/Drivers/Sensors/EncoderADC.h"
#include "Inverter/Drivers/Sensors/MAX22530.h"
#include "Inverter/Drivers/Sensors/PhaseCurrentADC.h"
#include "Inverter/SafetyLink.h"
#include "Inverter/Telemetry.h"
#include "Inverter/platform_api.h"

#include "main.h"
#include "tim.h"

#if __has_include("rte_build_info.h")
#include "rte_build_info.h"
#else
#define RTE_GRAPH_NAME "unknown"
#endif

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace Inverter::C2Diagnostics {
namespace {

volatile uint8_t s_override_mode = 0;

bool stringsEqual(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

} // namespace

bool imageEnabled() {
    return stringsEqual(RTE_GRAPH_NAME, "gen7_c2_hw_diag");
}

uint8_t overrideMode() {
    return s_override_mode;
}

bool safetySuppressed() {
    return imageEnabled() && s_override_mode >= 2;
}

} // namespace Inverter::C2Diagnostics

namespace {

using Inverter::ControlSupervisor;
using Inverter::FaultManager;
using Inverter::FaultSeverity;
using Inverter::dcLinkCurrentSensor;
using Inverter::dcLinkVoltageSensor;
using Inverter::encoderADC;
using Inverter::focControlManager;
using Inverter::openLoopController;
using Inverter::phaseCurrentADC;

constexpr uint32_t PHASE_MASKS[3] = {
    TIM_CCER_CC1E | TIM_CCER_CC1NE,
    TIM_CCER_CC2E | TIM_CCER_CC2NE,
    TIM_CCER_CC3E | TIM_CCER_CC3NE,
};
constexpr uint32_t ALL_PHASE_MASK = PHASE_MASKS[0] | PHASE_MASKS[1] | PHASE_MASKS[2];
constexpr char PHASE_NAMES[3] = {'U', 'V', 'W'};
constexpr uint16_t PHASE_GPIO_MASK = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                                     GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13;

void restorePhasePins() {
    HAL_TIM_MspPostInit(&htim1);
}

void driveStaticPhasePins(uint8_t phase, uint8_t side) {
    GPIO_InitTypeDef gpio = {};
    __HAL_RCC_GPIOE_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOE, PHASE_GPIO_MASK, GPIO_PIN_RESET);
    gpio.Pin = PHASE_GPIO_MASK;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOE, &gpio);
    const uint16_t selected = static_cast<uint16_t>(
        GPIO_PIN_8 << (phase * 2U + (side ? 0U : 1U)));
    HAL_GPIO_WritePin(GPIOE, selected, GPIO_PIN_SET);
}

struct PulseContext {
    uint32_t af1 = 0;
    bool break_disabled = false;
};

struct Extrema {
    float min = 0.0f;
    float max = 0.0f;

    void add(float value) {
        if (value < min) min = value;
        if (value > max) max = value;
    }
};

struct PulseMetrics {
    Extrema current[3];
    Extrema voltage[3];
    Extrema dc_current;
    float dc_voltage = 0.0f;
    uint32_t samples = 0;
};

void stopNormalControl() {
    if (ControlSupervisor::instance().isRunning()) ControlSupervisor::instance().stop();
    if (focControlManager().isRunning()) focControlManager().stop();
    if (openLoopController().isRunning()) openLoopController().stop();
    platform_set_control_outputs_enabled(false);
    PWM_StopSPWM();
}

void allOff(bool reset_override) {
    platform_set_control_outputs_enabled(false);
    CLEAR_BIT(TIM1->CCER, ALL_PHASE_MASK);
    PWM_StopSPWM();
    PWM_Stop();
    PWM_SetThreePhaseDuty(50.0f, 50.0f, 50.0f);
    PWM_DisableFocMode();
    GateDriver_DisableOutputs();
    restorePhasePins();
    if (reset_override) Inverter::C2Diagnostics::s_override_mode = 0;
}

bool preparePulse(uint32_t enabled_mask, const float duties[3], PulseContext& context) {
    stopNormalControl();
    GateDriver_DisableOutputs();
    restorePhasePins();
    const uint8_t mode = Inverter::C2Diagnostics::overrideMode();
    if (mode == 0 &&
        (FaultManager::instance().isSeverityActive(FaultSeverity::Critical) ||
         FaultManager::instance().isSeverityActive(FaultSeverity::High))) {
        Telemetry::printf("[C2] active Critical/High fault; use c2override 1 for diagnosis");
        FaultManager::instance().printSummary();
        return false;
    }
    if (mode > 0) FaultManager::instance().clearAll();

    SafetyLink_Resume();
    PWM_EnableFocMode();
    PWM_SetThreePhaseDuty(50.0f, 50.0f, 50.0f);
    TIM1->EGR = TIM_EGR_UG;

    GateDriver_EnablePower(true);
    HAL_Delay(50);
    GateDriver_DisableOutputs();
    HAL_Delay(1);
    GateDriver_EnableOutputs();
    HAL_Delay(100);

    const bool ready = GateDriver_IsReady();
    const bool fault = GateDriver_IsFault();
    if ((mode == 0 && !ready) || (mode < 2 && fault)) {
        Telemetry::printf("[C2] gate check refused: ready=%s fault=%s override=%u",
                          ready ? "Y" : "N", fault ? "Y" : "N",
                          static_cast<unsigned>(mode));
        GateDriver_DisableOutputs();
        PWM_DisableFocMode();
        return false;
    }

    if (mode >= 2) {
        context.af1 = TIM1->AF1;
        context.break_disabled = true;
        TIM1->AF1 &= ~TIM1_AF1_BKINE;
        __HAL_TIM_DISABLE_IT(&htim1, TIM_IT_BREAK);
    }

    PWM_ClearFault();
    PWM_Start();
    CLEAR_BIT(TIM1->CCER, ALL_PHASE_MASK);
    SET_BIT(TIM1->CCER, enabled_mask);
    PWM_SetThreePhaseDuty(duties[0], duties[1], duties[2]);
    return true;
}

PulseMetrics capturePulse(uint32_t duration_ms) {
    PulseMetrics metrics;
    const uint32_t start_us = platform_micros();
    const uint32_t duration_us = duration_ms * 1000U;
    while (static_cast<uint32_t>(platform_micros() - start_us) < duration_us) {
        float iu = 0.0f;
        float iv = 0.0f;
        float iw = 0.0f;
        phaseCurrentADC().latest(iu, iv, iw);
        metrics.current[0].add(iu);
        metrics.current[1].add(iv);
        metrics.current[2].add(iw);
        metrics.voltage[0].add(platform_phase_voltage_u());
        metrics.voltage[1].add(platform_phase_voltage_v());
        metrics.voltage[2].add(platform_phase_voltage_w());
        metrics.dc_voltage = dcLinkVoltageSensor().voltage();
        metrics.dc_current.add(dcLinkCurrentSensor().current());
        ++metrics.samples;

        const uint32_t sample_start = platform_micros();
        while (static_cast<uint32_t>(platform_micros() - sample_start) < 50U) {}
    }
    return metrics;
}

void finishPulse(PulseContext& context) {
    CLEAR_BIT(TIM1->CCER, ALL_PHASE_MASK);
    PWM_Stop();
    PWM_SetThreePhaseDuty(50.0f, 50.0f, 50.0f);
    GateDriver_DisableOutputs();
    if (context.break_disabled) {
        TIM1->AF1 = context.af1;
        __HAL_TIM_ENABLE_IT(&htim1, TIM_IT_BREAK);
    }
    PWM_DisableFocMode();
    platform_set_control_outputs_enabled(false);
}

void printPulse(const char* label, float selected_duty, uint32_t duration_ms,
                const PulseMetrics& metrics, bool ready, bool fault) {
    Telemetry::printf(
        "[C2] %s duty=%.1f ms=%lu n=%lu I U[%.2f,%.2f] V[%.2f,%.2f] W[%.2f,%.2f]",
        label, static_cast<double>(selected_duty),
        static_cast<unsigned long>(duration_ms),
        static_cast<unsigned long>(metrics.samples),
        static_cast<double>(metrics.current[0].min), static_cast<double>(metrics.current[0].max),
        static_cast<double>(metrics.current[1].min), static_cast<double>(metrics.current[1].max),
        static_cast<double>(metrics.current[2].min), static_cast<double>(metrics.current[2].max));
    Telemetry::printf(
        "[C2] %s V U[%.2f,%.2f] V[%.2f,%.2f] W[%.2f,%.2f] bus=%.2f idc[%.2f,%.2f]",
        label,
        static_cast<double>(metrics.voltage[0].min), static_cast<double>(metrics.voltage[0].max),
        static_cast<double>(metrics.voltage[1].min), static_cast<double>(metrics.voltage[1].max),
        static_cast<double>(metrics.voltage[2].min), static_cast<double>(metrics.voltage[2].max),
        static_cast<double>(metrics.dc_voltage),
        static_cast<double>(metrics.dc_current.min), static_cast<double>(metrics.dc_current.max));
    Telemetry::printf(
        "[C2] %s raw U=%lu/%lu V=%lu/%lu DCL=%lu/%lu ready=%s fault=%s flags=0x%08lX",
        label,
        static_cast<unsigned long>(phaseCurrentADC().lastRawUSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawURef()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawVSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawVRef()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawDclSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawDclRef()),
        ready ? "Y" : "N", fault ? "Y" : "N",
        static_cast<unsigned long>(FaultManager::instance().activeFlags()));
}

bool runPulse(const char* label, uint32_t enabled_mask, const float duties[3],
              float selected_duty, uint32_t duration_ms) {
    PulseContext context;
    if (!preparePulse(enabled_mask, duties, context)) return false;
    const PulseMetrics metrics = capturePulse(duration_ms);
    const bool ready = GateDriver_IsReady();
    const bool fault = GateDriver_IsFault();
    finishPulse(context);
    printPulse(label, selected_duty, duration_ms, metrics, ready, fault);
    return true;
}

bool runSingle(uint8_t phase, uint8_t side, float selected_duty, uint32_t duration_ms) {
    float duties[3] = {50.0f, 50.0f, 50.0f};
    duties[phase] = side ? selected_duty : 100.0f - selected_duty;
    char label[8];
    std::snprintf(label, sizeof(label), "%c.%c", PHASE_NAMES[phase], side ? 'H' : 'L');
    return runPulse(label, PHASE_MASKS[phase], duties, selected_duty, duration_ms);
}

bool runHold(uint8_t phase, uint8_t side) {
    if (Inverter::C2Diagnostics::overrideMode() >= 2) {
        Telemetry::printf("[C2] hold refused in override 2; use c2override 0 or 1");
        return false;
    }
    float duties[3] = {50.0f, 50.0f, 50.0f};
    duties[phase] = side ? 100.0f : 0.0f;
    PulseContext context;
    if (!preparePulse(PHASE_MASKS[phase], duties, context)) return false;
    PWM_Stop();
    CLEAR_BIT(TIM1->CCER, ALL_PHASE_MASK);
    driveStaticPhasePins(phase, side);
    Telemetry::printf("[C2] HOLD %c.%c ON continuously until c2off; ready=%s fault=%s",
                      PHASE_NAMES[phase], side ? 'H' : 'L',
                      GateDriver_IsReady() ? "Y" : "N",
                      GateDriver_IsFault() ? "Y" : "N");
    return true;
}

bool runPair(uint8_t high_phase, uint8_t low_phase, float selected_duty, uint32_t duration_ms) {
    if (high_phase == low_phase) {
        Telemetry::printf("[C2] pair requires different high and low phases");
        return false;
    }
    float duties[3] = {50.0f, 50.0f, 50.0f};
    duties[high_phase] = selected_duty;
    duties[low_phase] = 100.0f - selected_duty;
    char label[8];
    std::snprintf(label, sizeof(label), "%c>%c", PHASE_NAMES[high_phase], PHASE_NAMES[low_phase]);
    return runPulse(label, PHASE_MASKS[high_phase] | PHASE_MASKS[low_phase],
                    duties, selected_duty, duration_ms);
}

void printSense() {
    float iu = 0.0f;
    float iv = 0.0f;
    float iw = 0.0f;
    phaseCurrentADC().latest(iu, iv, iw);
    Telemetry::printf(
        "[C2] I U=%.3f V=%.3f W=%.3f offU=%.3f offV=%.3f raw=%lu,%lu,%lu,%lu dcl=%lu,%lu",
        static_cast<double>(iu), static_cast<double>(iv), static_cast<double>(iw),
        static_cast<double>(phaseCurrentADC().lastOffsetU()),
        static_cast<double>(phaseCurrentADC().lastOffsetV()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawUSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawVSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawURef()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawVRef()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawDclSig()),
        static_cast<unsigned long>(phaseCurrentADC().lastRawDclRef()));
    Telemetry::printf(
        "[C2] V U=%.3f V=%.3f W=%.3f bus=%.3f idc=%.3f enc=%.3f,%lu,%lu",
        static_cast<double>(platform_phase_voltage_u()),
        static_cast<double>(platform_phase_voltage_v()),
        static_cast<double>(platform_phase_voltage_w()),
        static_cast<double>(dcLinkVoltageSensor().voltage()),
        static_cast<double>(dcLinkCurrentSensor().current()),
        static_cast<double>(encoderADC().lastAngle()),
        static_cast<unsigned long>(encoderADC().lastRawSin()),
        static_cast<unsigned long>(encoderADC().lastRawCos()));
    Telemetry::printf(
        "[C2] gate ready=%s fault=%s power=%u reset=%u MOE=%u CCER=0x%04lX AF1=0x%04lX override=%u freq=%.0f",
        GateDriver_IsReady() ? "Y" : "N", GateDriver_IsFault() ? "Y" : "N",
        static_cast<unsigned>(HAL_GPIO_ReadPin(GATE_DRIVER_POWER_ENABLE_GPIO_Port,
                                               GATE_DRIVER_POWER_ENABLE_Pin)),
        static_cast<unsigned>(HAL_GPIO_ReadPin(GATE_DRIVER_RESET_GPIO_Port,
                                               GATE_DRIVER_RESET_Pin)),
        static_cast<unsigned>((TIM1->BDTR & TIM_BDTR_MOE) != 0U),
        static_cast<unsigned long>(TIM1->CCER), static_cast<unsigned long>(TIM1->AF1),
        static_cast<unsigned>(Inverter::C2Diagnostics::overrideMode()),
        static_cast<double>(PWM_GetFrequency()));
}

void printMax() {
    Inverter::MAX22530& adc = dcLinkVoltageSensor().adc();
    uint16_t product = 0;
    uint16_t control = 0;
    uint16_t interrupt_enable = 0;
    const bool product_ok = adc.readRegister(0x00, product);
    const bool control_ok = adc.readRegister(0x14, control);
    const bool interrupt_ok = adc.readRegister(0x13, interrupt_enable);
    uint16_t raw[4] = {};
    const bool burst_ok = adc.burstReadRaw(raw);
    Telemetry::printf("[C2] MAX prod=%s:0x%04X control=%s:0x%04X inten=%s:0x%04X burst=%s",
                      product_ok ? "ok" : "fail", product,
                      control_ok ? "ok" : "fail", control,
                      interrupt_ok ? "ok" : "fail", interrupt_enable,
                      burst_ok ? "ok" : "fail");
    Telemetry::printf("[C2] MAX raw U=%u V=%u W=%u DC=%u irq=%lu dma=%lu err=%lu crc=%lu",
                      static_cast<unsigned>(raw[0]), static_cast<unsigned>(raw[1]),
                      static_cast<unsigned>(raw[2]), static_cast<unsigned>(raw[3]),
                      static_cast<unsigned long>(adc.irqCount()),
                      static_cast<unsigned long>(adc.dmaCompleteCount()),
                      static_cast<unsigned long>(adc.dmaErrorCount()),
                      static_cast<unsigned long>(adc.crcErrorCount()));
}

void printGuide() {
    Telemetry::printf("[C2] GUIDE: full manual is Documentation doc OV-C2-DIAG-FW");
    Telemetry::printf("[C2] FLASH: open Assets/Examples/gen7_c2_hw_diag.json in RTE Studio, connect Gen7, press F5");
    Telemetry::printf("[C2] START: c2sense; c2max; fault status. Between tests require MOE=0 CCER=0");
    Telemetry::printf("[C2] SELFTEST: c2selftest checks core/sensors/I2C/FRAM/CAN; c2cantest repeats CAN only");
    Telemetry::printf("[C2] POWER: main PWR1 and coprocessor PWR2 are in series; power=1 reports only PWR1 request");
    Telemetry::printf("[C2] RECOVER: c2off; fault clear all; wait for ARMED; fault clear all again");
    Telemetry::printf("[C2] BENCH HOLD: c2override 2; fault clear all. DC source and IGBT gate connectors disconnected");
    Telemetry::printf("[C2] PULSE: phase 0=U 1=V 2=W, side 0=L 1=H; c2fire 0 1 5 10 = U high 5%% for 10 ms");
    Telemetry::printf("[C2] HOLD: c2hold 1 1 drives V high by direct GPIO until c2off; coprocessor USB PINS reads logic pins");
    Telemetry::printf("[C2] RESET: active-low and asserted after every pulse; gaterst 0 holds released, gaterst 1 asserts");
    Telemetry::printf("[C2] DESAT: IGBT connectors removed. Open C-E should fault; shorted C-E should not");
    Telemetry::printf("[C2] SCAN: c2scan 100 20 gives six 20 ms bursts; record ready and fault, scope actual gate/DESAT");
    Telemetry::printf("[C2] GATE MEASURE: each MGJ2 +15V_B/-9V_B to its own GND_B; NCV pin 15 to GND_A; TP2 shared READY");
    Telemetry::printf("[C2] MAX: valid prod=0001/0081. ok only means HAL transfer completed, not that the ADC replied");
    Telemetry::printf("[C2] MAX MEASURE: IC2 pins 10/11=3V3, 9=GNDL, 14=SCK, 12=SDO, 15=CS, 16=INT");
    Telemetry::printf("[C2] OVERRIDE: 0=guarded; 1=ignore RDY/latched; 2=also suppress software/BKIN (bench only)");
    Telemetry::printf("[C2] OFF: c2off stops outputs and restores guarded mode but leaves gate-power request unchanged");
    Telemetry::printf("[C2] RETURN: flash a normal graph before motor operation; never motor-run with override 2");
}

class C2HelpCommand : public CommandInterface {
public:
    C2HelpCommand() : CommandInterface("c2", "Gen7 C2 diagnostic summary; run c2guide for the guided workflow") {}

    void execute(const ArgValue*, CommandContext&) override {
        Telemetry::printf("[C2] c2guide | c2selftest | c2cantest | c2sense | c2max [reinit] | c2freq [hz] | c2override <0|1|2> | c2off");
        Telemetry::printf("[C2] c2fire <phase0-2> <side0=L/1=H> <on_pct> [ms] | c2hold <phase> <side>");
        Telemetry::printf("[C2] c2scan [on_pct] [ms] | c2pair <high> <low> <on_pct> [ms] | c2pairscan [on_pct] [ms]");
        Telemetry::printf("[C2] override 0=guarded 1=ignore latched faults+RDY 2=also suppress software/BKIN shutdown during pulses");
        printSense();
    }
};

class C2GuideCommand : public CommandInterface {
public:
    C2GuideCommand() : CommandInterface("c2guide", "Step-by-step C2 flashing, power recovery, pulse tests, and probe points") {}
    void execute(const ArgValue*, CommandContext&) override { printGuide(); }
};

class C2SenseCommand : public CommandInterface {
public:
    C2SenseCommand() : CommandInterface("c2sense", "Print raw C2 currents, voltages, gates and timer state") {}
    void execute(const ArgValue*, CommandContext&) override { printSense(); }
};

class C2MaxCommand : public CommandInterface {
public:
    C2MaxCommand()
      : CommandInterface("c2max", "Read MAX22530 registers/raw channels; optional 1 reinitializes it",
            ArgSpec{"reinit", "", 0.0f, 1.0f, 0.0f, false, ArgSpec::INT}) {}
    void execute(const ArgValue* args, CommandContext&) override {
        if (args[0].present && args[0].f_val != 0.0f) {
            const bool ok = dcLinkVoltageSensor().init();
            Telemetry::printf("[C2] MAX reinit=%s", ok ? "ok" : "failed");
        }
        printMax();
    }
};

class C2OffCommand : public CommandInterface {
public:
    C2OffCommand() : CommandInterface("c2off", "Disable every switch, assert gate reset and restore guarded mode") {}
    void execute(const ArgValue*, CommandContext&) override {
        stopNormalControl();
        allOff(true);
        Telemetry::printf("[C2] OFF: all channels disabled, gate reset asserted, override=0");
    }
};

class C2OverrideCommand : public CommandInterface {
public:
    C2OverrideCommand()
      : CommandInterface("c2override", "Set diagnostic override: 0=guarded 1=RDY/latched 2=full pulse override",
            ArgSpec{"mode", "", 0.0f, 2.0f, 0.0f, true, ArgSpec::INT}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        const uint8_t mode = static_cast<uint8_t>(args[0].f_val);
        if (mode == 0) {
            stopNormalControl();
            allOff(true);
        } else {
            Inverter::C2Diagnostics::s_override_mode = mode;
            FaultManager::instance().clearAll();
        }
        Telemetry::printf("[C2] override=%u (0=guarded 1=RDY/latched 2=full pulse override)",
                          static_cast<unsigned>(mode));
    }
};

class C2FrequencyCommand : public CommandInterface {
public:
    C2FrequencyCommand()
      : CommandInterface("c2freq", "Set/read diagnostic PWM frequency",
            ArgSpec{"hz", "Hz", 100.0f, 16000.0f, 0.0f, false, ArgSpec::FLOAT}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        if (args[0].present) PWM_SetFrequency(static_cast<uint32_t>(args[0].f_val + 0.5f));
        Telemetry::printf("[C2] freq=%.0f update=%.0f",
                          static_cast<double>(PWM_GetFrequency()),
                          static_cast<double>(PWM_GetUpdateFrequency()));
    }
};

class C2FireCommand : public CommandInterface {
public:
    C2FireCommand()
      : CommandInterface("c2fire", "Pulse one IGBT: phase 0-2, side 0=L/1=H, selected on-time %, ms",
            {ArgSpec{"phase", "", 0.0f, 2.0f, 0.0f, true, ArgSpec::INT},
             ArgSpec{"side", "", 0.0f, 1.0f, 0.0f, true, ArgSpec::INT},
             ArgSpec{"on_pct", "%", 0.0f, 100.0f, 20.0f, true, ArgSpec::FLOAT},
             ArgSpec{"ms", "ms", 1.0f, 1000.0f, 10.0f, false, ArgSpec::INT}}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        runSingle(static_cast<uint8_t>(args[0].f_val), static_cast<uint8_t>(args[1].f_val),
                  args[2].f_val, static_cast<uint32_t>(args[3].f_val));
    }
};

class C2HoldCommand : public CommandInterface {
public:
    C2HoldCommand()
      : CommandInterface("c2hold", "Hold one switch on until c2off: phase 0-2, side 0=L/1=H; guarded modes only",
            {ArgSpec{"phase", "", 0.0f, 2.0f, 0.0f, true, ArgSpec::INT},
             ArgSpec{"side", "", 0.0f, 1.0f, 0.0f, true, ArgSpec::INT}}) {}
    void execute(const ArgValue* args, CommandContext&) override {
        runHold(static_cast<uint8_t>(args[0].f_val), static_cast<uint8_t>(args[1].f_val));
    }
};

class C2ScanCommand : public CommandInterface {
public:
    C2ScanCommand()
      : CommandInterface("c2scan", "Pulse all six IGBTs individually with min/max sensor reports",
            {ArgSpec{"on_pct", "%", 0.0f, 100.0f, 20.0f, false, ArgSpec::FLOAT},
             ArgSpec{"ms", "ms", 1.0f, 1000.0f, 10.0f, false, ArgSpec::INT}}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        for (uint8_t phase = 0; phase < 3; ++phase) {
            for (uint8_t side = 0; side < 2; ++side) {
                if (!runSingle(phase, side, args[0].f_val,
                               static_cast<uint32_t>(args[1].f_val))) return;
            }
        }
    }
};

class C2PairCommand : public CommandInterface {
public:
    C2PairCommand()
      : CommandInterface("c2pair", "Pulse a high-side/low-side conduction pair; phases must differ",
            {ArgSpec{"high_phase", "", 0.0f, 2.0f, 0.0f, true, ArgSpec::INT},
             ArgSpec{"low_phase", "", 0.0f, 2.0f, 0.0f, true, ArgSpec::INT},
             ArgSpec{"on_pct", "%", 0.0f, 100.0f, 10.0f, true, ArgSpec::FLOAT},
             ArgSpec{"ms", "ms", 1.0f, 1000.0f, 10.0f, false, ArgSpec::INT}}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        runPair(static_cast<uint8_t>(args[0].f_val), static_cast<uint8_t>(args[1].f_val),
                args[2].f_val, static_cast<uint32_t>(args[3].f_val));
    }
};

class C2PairScanCommand : public CommandInterface {
public:
    C2PairScanCommand()
      : CommandInterface("c2pairscan", "Test all six directed phase pairs for conduction",
            {ArgSpec{"on_pct", "%", 0.0f, 100.0f, 10.0f, false, ArgSpec::FLOAT},
             ArgSpec{"ms", "ms", 1.0f, 1000.0f, 10.0f, false, ArgSpec::INT}}) {}

    void execute(const ArgValue* args, CommandContext&) override {
        for (uint8_t high = 0; high < 3; ++high) {
            for (uint8_t low = 0; low < 3; ++low) {
                if (high == low) continue;
                if (!runPair(high, low, args[0].f_val,
                             static_cast<uint32_t>(args[1].f_val))) return;
            }
        }
    }
};

C2HelpCommand s_c2_help;
C2GuideCommand s_c2_guide;
C2SenseCommand s_c2_sense;
C2MaxCommand s_c2_max;
C2OffCommand s_c2_off;
C2OverrideCommand s_c2_override;
C2FrequencyCommand s_c2_frequency;
C2FireCommand s_c2_fire;
C2HoldCommand s_c2_hold;
C2ScanCommand s_c2_scan;
C2PairCommand s_c2_pair;
C2PairScanCommand s_c2_pair_scan;

} // namespace

void registerC2DiagnosticsCommands(CommandManager& mgr) {
    if (!Inverter::C2Diagnostics::imageEnabled()) return;
    mgr.registerCommand(&s_c2_help);
    mgr.registerCommand(&s_c2_guide);
    mgr.registerCommand(&s_c2_sense);
    mgr.registerCommand(&s_c2_max);
    mgr.registerCommand(&s_c2_off);
    mgr.registerCommand(&s_c2_override);
    mgr.registerCommand(&s_c2_frequency);
    mgr.registerCommand(&s_c2_fire);
    mgr.registerCommand(&s_c2_hold);
    mgr.registerCommand(&s_c2_scan);
    mgr.registerCommand(&s_c2_pair);
    mgr.registerCommand(&s_c2_pair_scan);
    registerC2SelfTestCommands(mgr);
}
