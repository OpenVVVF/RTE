#pragma once

void RteTelemetryInit(void);
void RteTelemetryLog(const char* key, float value);
void RteTelemetryPublish(void);
