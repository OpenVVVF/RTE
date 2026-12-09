#include "external_mode.h"

#include "AppState.h"
#include "board.h"
#include "platform_api.h"
#include "telemetry.h"
#include "driverlib.h"
#include "rte_build_info.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RTE_TRACE_SAMPLES 256U

struct VarRef {
    const RteParamDesc* desc;
    void* state;
};

static float g_trace[RTE_TRACE_SAMPLES][4];
static volatile uint16_t g_trace_head;
static volatile uint16_t g_trace_count;
static volatile bool g_trace_armed;
static volatile bool g_trace_triggered;
static bool g_control_active;
static char g_command[192];
static uint16_t g_command_len;
static uint32_t g_last_metadata_us;

static void LogMetadata(void) {
    RteTelemetryLogString("fw_manifest", RTE_BUILD_MANIFEST);
    RteTelemetryLogString("fw_graph", RTE_GRAPH_NAME);
    RteTelemetryLogString("fw_graph_hash", RTE_GRAPH_HASH);
    RteTelemetryLogString("control_state", platform_has_critical_fault() ? "FAULT" :
                          g_control_active ? "RUNNING" : "IDLE");
}

static void SetPwmOff(void) {
    uint16_t module;
    g_control_active = false;
    for (module = 1U; module <= 12U; ++module) {
        RteBoardEpwmWrite(module, 1U, 0.0f);
        RteBoardEpwmWrite(module, 2U, 0.0f);
    }
}

static bool FindVarInTable(const RteParamDesc* table, size_t count, void* state,
                           const char* name, VarRef* result) {
    size_t i;
    for (i = 0; i < count; ++i) {
        if (strcmp(table[i].name, name) == 0) {
            result->desc = &table[i];
            result->state = state;
            return true;
        }
    }
    return false;
}

static bool FindVar(const char* name, VarRef* result) {
    return FindVarInTable(app::g_app_loop_vars, app::g_app_loop_var_count,
                          &appState.app_loop, name, result) ||
           FindVarInTable(app::g_tim_isr_vars, app::g_tim_isr_var_count,
                          &appState.tim_isr, name, result);
}

static void ListVars(void) {
    size_t i;
    for (i = 0; i < app::g_app_loop_var_count; ++i)
        RteTelemetryPrint(app::g_app_loop_vars[i].name);
    for (i = 0; i < app::g_tim_isr_var_count; ++i)
        RteTelemetryPrint(app::g_tim_isr_vars[i].name);
}

static void TraceStatus(void) {
    char line[96];
    snprintf(line, sizeof(line), "armed=%u triggered=%u samples=%u rate_hz=%lu",
             g_trace_armed ? 1U : 0U, g_trace_triggered ? 1U : 0U,
             g_trace_count, (unsigned long)RTE_C2000_PWM_HZ);
    RteTelemetryPrint(line);
}

static void TraceRead(const char* offset_text, const char* count_text) {
    uint16_t offset = 0U;
    uint16_t count = 1U;
    uint16_t i;
    if (offset_text) offset = (uint16_t)strtoul(offset_text, 0, 0);
    if (count_text) count = (uint16_t)strtoul(count_text, 0, 0);
    if (count > 8U) count = 8U;
    if (offset >= g_trace_count || count == 0U) {
        RteTelemetryPrint("ERR trace range");
        return;
    }
    if (offset + count > g_trace_count) count = g_trace_count - offset;
    for (i = 0; i < count; ++i) {
        const uint16_t sample_index = offset + i;
        const uint16_t index = (g_trace_head + RTE_TRACE_SAMPLES - g_trace_count +
                                sample_index) % RTE_TRACE_SAMPLES;
        float values[4];
        char line[96];
        DINT;
        values[0] = g_trace[index][0];
        values[1] = g_trace[index][1];
        values[2] = g_trace[index][2];
        values[3] = g_trace[index][3];
        EINT;
        snprintf(line, sizeof(line), "T %u %.6g %.6g %.6g %.6g", sample_index,
                 values[0], values[1], values[2], values[3]);
        RteTelemetryPrint(line);
    }
}

static void HandleCommand(char* line) {
    char* command = strtok(line, " \t");
    char* a = strtok(0, " \t");
    char* b = strtok(0, " \t");
    if (!command) return;

    if (strcmp(command, "help") == 0) {
        RteTelemetryPrint("=== Command Reference (6 commands) ===");
        RteTelemetryPrint("control start|stop|status|reset");
        RteTelemetryPrint("var list|get|set <name> [value]");
        RteTelemetryPrint("scope all|none|add|remove|list [key]");
        RteTelemetryPrint("trace arm|trigger|status|read [offset] [count]");
        RteTelemetryPrint("status");
        RteTelemetryPrint("help");
    } else if (strcmp(command, "control") == 0) {
        if (a && strcmp(a, "start") == 0) {
            if (platform_has_critical_fault()) {
                RteTelemetryPrint("ERR latched fault; reset required");
            } else {
                g_control_active = true;
                RteTelemetryLogString("control_state", "RUNNING");
                RteTelemetryPrint("OK control RUNNING");
            }
        } else if (a && strcmp(a, "stop") == 0) {
            SetPwmOff();
            RteTelemetryLogString("control_state", "IDLE");
            RteTelemetryPrint("OK control IDLE");
        } else if (a && strcmp(a, "reset") == 0) {
            if (g_control_active) {
                RteTelemetryPrint("ERR stop before reset");
            } else {
                app::AppLoopStart(appState.app_loop);
                app::TimIsrStart(appState.tim_isr);
                RteTelemetryPrint("OK graph state reset");
            }
        } else {
            char response[96];
            snprintf(response, sizeof(response), "%s outputs=%u",
                     platform_has_critical_fault() ? "FAULT" :
                     g_control_active ? "RUNNING" : "IDLE",
                     (g_control_active && !platform_has_critical_fault()) ? 1U : 0U);
            RteTelemetryPrint(response);
        }
    } else if (strcmp(command, "var") == 0 || strcmp(command, "set") == 0) {
        const char* operation = command;
        if (strcmp(command, "var") == 0) {
            if (!a) {
                RteTelemetryPrint("ERR var list|get|set");
                return;
            }
            operation = a;
            a = b;
            b = strtok(0, " \t");
        }
        if (strcmp(operation, "list") == 0) {
            ListVars();
        } else if (a && (strcmp(operation, "get") == 0 ||
                         strcmp(operation, "set") == 0 || strcmp(operation, "var") == 0)) {
            VarRef ref;
            char response[96];
            if (!FindVar(a, &ref)) {
                RteTelemetryPrint("ERR unknown variable");
                return;
            }
            if (strcmp(operation, "set") == 0 || strcmp(operation, "var") == 0) {
                float value;
                if (!b) {
                    RteTelemetryPrint("ERR value required");
                    return;
                }
                value = (float)strtod(b, 0);
                DINT;
                ref.desc->set(ref.state, value);
                EINT;
            }
            snprintf(response, sizeof(response), "%s=%.7g", a,
                     ref.desc->get(ref.state));
            RteTelemetryPrint(response);
        } else {
            RteTelemetryPrint("ERR var list|get|set");
        }
    } else if (strcmp(command, "scope") == 0) {
        if (a && strcmp(a, "all") == 0) RteTelemetryScopeAll(true);
        else if (a && strcmp(a, "none") == 0) RteTelemetryScopeAll(false);
        else if (a && strcmp(a, "add") == 0 && b) RteTelemetryScopeSet(b, true);
        else if (a && strcmp(a, "remove") == 0 && b) RteTelemetryScopeSet(b, false);
        else if (a && strcmp(a, "list") == 0) RteTelemetryScopeList();
        else RteTelemetryPrint("ERR scope all|none|add|remove|list");
    } else if (strcmp(command, "trace") == 0) {
        if (a && strcmp(a, "arm") == 0) {
            g_trace_head = 0U;
            g_trace_count = 0U;
            g_trace_triggered = false;
            g_trace_armed = true;
            RteTelemetryPrint("OK trace armed");
        } else if (a && strcmp(a, "trigger") == 0) {
            g_trace_triggered = true;
            RteTelemetryPrint("OK trace triggered");
        } else if (a && strcmp(a, "status") == 0) {
            TraceStatus();
        } else if (a && strcmp(a, "read") == 0) {
            TraceRead(b, strtok(0, " \t"));
        } else {
            RteTelemetryPrint("ERR trace arm|trigger|status|read");
        }
    } else if (strcmp(command, "status") == 0) {
        char response[96];
        snprintf(response, sizeof(response), "%s graph=%s hash=%s",
                 g_control_active ? "RUNNING" : "IDLE", RTE_GRAPH_NAME, RTE_GRAPH_HASH);
        RteTelemetryPrint(response);
    } else {
        RteTelemetryPrint("ERR unknown command");
    }
}

void RteExternalInit(void) {
    g_control_active = false;
    RteTelemetryLogString("control_state", "IDLE");
    LogMetadata();
    g_last_metadata_us = platform_micros();
}

void RteExternalPoll(void) {
    uint16_t received = 0U;
    const uint32_t now = platform_micros();
    if ((uint32_t)(now - g_last_metadata_us) >= 5000000UL) {
        g_last_metadata_us = now;
        LogMetadata();
    }
    while (SCI_getRxFIFOStatus(SCIA_BASE) != SCI_FIFO_RX0 && received++ < 64U) {
        const char value = (char)(SCI_readCharNonBlocking(SCIA_BASE) & 0xFFU);
        if (value == '\r' || value == '\n') {
            if (g_command_len > 0U) {
                g_command[g_command_len] = '\0';
                HandleCommand(g_command);
                g_command_len = 0U;
            }
        } else if (g_command_len + 1U < sizeof(g_command)) {
            g_command[g_command_len++] = value;
        } else {
            g_command_len = 0U;
            RteTelemetryPrint("ERR command too long");
        }
    }
}

bool RteExternalControlActive(void) {
    return g_control_active && !platform_has_critical_fault();
}

void RteExternalOnFault(void) {
    g_control_active = false;
    g_trace_triggered = true;
    RteTelemetryLogString("control_state", "FAULT");
}

void RteExternalTraceCapture(float v0, float v1, float v2, float v3) {
    uint16_t index;
    if (!g_trace_armed || g_trace_triggered) return;
    index = g_trace_head;
    g_trace[index][0] = v0;
    g_trace[index][1] = v1;
    g_trace[index][2] = v2;
    g_trace[index][3] = v3;
    g_trace_head = (index + 1U) % RTE_TRACE_SAMPLES;
    if (g_trace_count < RTE_TRACE_SAMPLES) ++g_trace_count;
}
