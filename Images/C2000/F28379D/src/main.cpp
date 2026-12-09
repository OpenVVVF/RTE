#include "AppState.h"
#include "board.h"
#include "platform_api.h"
#include "external_mode.h"
#include "telemetry.h"
#include "driverlib.h"
extern "C" {
#include "device.h"
}

#include <string.h>

AppState appState;

__interrupt void RteEpwm1Isr(void) {
    RteBoardLatchAdc();
    platform_set_current_domain_dt(1.0f / (float)RTE_C2000_PWM_HZ);
    // RTE_EMIT: tim_isr step
    EPWM_clearEventTriggerInterruptFlag(EPWM1_BASE);
    Interrupt_clearACKGroup(INTERRUPT_ACK_GROUP3);
}

int main(void) {
    uint32_t last_app_us = (uint32_t)(0UL - 1000UL);
    uint32_t last_telemetry_us = (uint32_t)(0UL - 10000UL);
#ifdef _FLASH
    memcpy(&RamfuncsRunStart, &RamfuncsLoadStart, (size_t)&RamfuncsLoadSize);
#endif
    Device_init();
    RteBoardInit(&RteEpwm1Isr);
    RteTelemetryInit();

    // RTE_EMIT: app_loop init
    // RTE_EMIT: tim_isr init

    RteExternalInit();

    EINT;
    ERTM;
    for (;;) {
        const uint32_t now_us = platform_micros();
        RteExternalPoll();
        if ((uint32_t)(now_us - last_app_us) >= 1000UL) {
            last_app_us = now_us;
            platform_set_current_domain_dt(1.0f / (float)RTE_C2000_APP_LOOP_HZ);
            // RTE_EMIT: app_loop step
        }
        if ((uint32_t)(now_us - last_telemetry_us) >= 10000UL) {
            last_telemetry_us = now_us;
            RteTelemetryLog("tim_isr_hz", (float)RTE_C2000_PWM_HZ);
            RteTelemetryLog("app_loop_hz", (float)RTE_C2000_APP_LOOP_HZ);
            RteTelemetryLog("tim_isr_running", 1.0f);
            RteTelemetryLog("control_outputs_enabled",
                            RteExternalControlActive() ? 1.0f : 0.0f);
            RteTelemetryLog("telemetry_tx_dropped",
                            (float)RteTelemetryDroppedFrames());
            RteTelemetryPublish();
        }
    }
}
