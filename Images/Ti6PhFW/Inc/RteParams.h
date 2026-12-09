#pragma once

#include <stddef.h>

struct RteParamDesc {
    const char* name;
    void (*set)(void* state, float value);
    float (*get)(const void* state);
};
