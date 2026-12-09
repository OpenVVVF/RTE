#pragma once

// RTE_EMIT: app_loop state
// RTE_EMIT: tim_isr state
// RTE_EMIT: adc_isr state

struct AppState {
    app::AppLoopState app_loop;
    app::TimIsrState tim_isr;
    app::AdcIsrState adc_isr;
};

extern AppState appState;
