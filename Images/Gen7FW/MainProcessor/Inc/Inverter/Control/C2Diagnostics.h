#pragma once

#include <cstdint>

namespace Inverter::C2Diagnostics {

bool imageEnabled();
uint8_t overrideMode();
bool safetySuppressed();

} // namespace Inverter::C2Diagnostics
