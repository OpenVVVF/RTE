#pragma once

struct RteParamDesc {
    const char* name;
    void (*set)(void* state, float value);
    float (*get)(const void* state);
};
