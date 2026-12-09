#pragma once

#include <stdbool.h>

void RteExternalInit(void);
void RteExternalPoll(void);
bool RteExternalControlActive(void);
void RteExternalOnFault(void);
void RteExternalTraceCapture(float v0, float v1, float v2, float v3);
