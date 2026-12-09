#pragma once

#include <stdbool.h>
#include <stdint.h>

void RteTelemetryInit(void);
void RteTelemetryLog(const char* key, float value);
void RteTelemetryLogString(const char* key, const char* value);
void RteTelemetryPrint(const char* text);
void RteTelemetryScopeAll(bool subscribed);
void RteTelemetryScopeSet(const char* key, bool subscribed);
void RteTelemetryScopeList(void);
uint32_t RteTelemetryDroppedFrames(void);
void RteTelemetryPublish(void);
