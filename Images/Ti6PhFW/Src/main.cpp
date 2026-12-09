#include "AppState.h"
#include "board.h"
extern "C" {
#include "device.h"
}

AppState appState;

int main(void) {
    Device_init();
    Device_initGPIO();
    Board_init();

    // RTE_EMIT: app_loop init
    // RTE_EMIT: tim_isr init
    // RTE_EMIT: adc_isr init

    Board_enableInterrupts();
    for (;;) {
        // RTE_EMIT: app_loop step
        if (Board_hasCriticalFault()) {
            Board_pwmSetEnabled(false);
        }
    }
}
