#pragma once

// Generated firmware uses these quantity aliases so physical units are checked at compile time.
// The unit library underneath is Au (https://github.com/aurora-opensource/au), vendored as a
// single header at Lib/InverterCodegen/third_party/au/au.hh.

#if defined(__TI_COMPILER_VERSION__)

#include <stddef.h>

namespace rte {

// cl2000 currently supports C++03, while Au requires C++20. C2000 graphs use
// scalar storage until a C++03 unit implementation is available.
typedef float Current;
typedef float Voltage;
typedef float Angle;
typedef float Time;
typedef float Frequency;
typedef float Torque;
typedef float AngularVelocity;
typedef float Temperature;
typedef float Dimensionless;
typedef bool Boolean;

inline Current Amperes(float v) { return v; }
inline Voltage Volts(float v) { return v; }
inline Angle Radians(float v) { return v; }
inline Time Seconds(float v) { return v; }
inline Frequency Hertz(float v) { return v; }
inline Temperature Celsius(float v) { return v; }
inline Torque NewtonMeters(float v) { return v; }
inline AngularVelocity RadiansPerSecond(float v) { return v; }

struct AbcCurrent { Current a; Current b; Current c; };
struct AbcVoltage { Voltage a; Voltage b; Voltage c; };
struct AlphaBetaCurrent { Current alpha; Current beta; };
struct AlphaBetaVoltage { Voltage alpha; Voltage beta; };
struct DqCurrent { Current d; Current q; };
struct DqVoltage { Voltage d; Voltage q; };

}  // namespace rte

#else

#include "au/au.hh"

namespace rte {

using Current = au::Quantity<au::Amperes, float>;
using Voltage = au::Quantity<au::Volts, float>;
using Angle = au::Quantity<au::Radians, float>;
using Time = au::Quantity<au::Seconds, float>;
using Frequency = au::Quantity<au::Hertz, float>;

using Torque = au::Quantity<decltype(au::newtons * au::meters)::Unit, float>;
using AngularVelocity = au::Quantity<decltype(au::radians / au::seconds)::Unit, float>;
using Temperature = au::Quantity<au::Celsius, float>;
using Dimensionless = float;
using Boolean = bool;

inline constexpr Current Amperes(float v) { return au::amperes(v); }
inline constexpr Voltage Volts(float v) { return au::volts(v); }
inline constexpr Angle Radians(float v) { return au::radians(v); }
inline constexpr Time Seconds(float v) { return au::seconds(v); }
inline constexpr Frequency Hertz(float v) { return au::hertz(v); }
inline constexpr Temperature Celsius(float v) { return au::celsius_qty(v); }

inline constexpr Torque NewtonMeters(float v) {
    return au::newtons(v) * au::meters(1.0f);
}
inline constexpr AngularVelocity RadiansPerSecond(float v) {
    return au::radians(v) / au::seconds(1.0f);
}

struct AbcCurrent {
    Current a;
    Current b;
    Current c;
};

struct AbcVoltage {
    Voltage a;
    Voltage b;
    Voltage c;
};

struct AlphaBetaCurrent {
    Current alpha;
    Current beta;
};

struct AlphaBetaVoltage {
    Voltage alpha;
    Voltage beta;
};

struct DqCurrent {
    Current d;
    Current q;
};

struct DqVoltage {
    Voltage d;
    Voltage q;
};

}  // namespace rte

#endif
