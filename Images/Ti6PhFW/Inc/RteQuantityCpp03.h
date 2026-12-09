#pragma once

namespace au {
struct Amperes;
struct Volts;
struct Radians;
struct Seconds;
struct Hertz;
struct Celsius;
struct NewtonMeters;
struct RadiansPerSecond;
}

namespace rte {

template<typename Unit>
struct Quantity {
    float value;
    Quantity() : value(0.0f) {}
    explicit Quantity(float v) : value(v) {}
    template<typename OtherUnit>
    float in(OtherUnit) const { return value; }
};

template<typename Unit>
Quantity<Unit> operator+(Quantity<Unit> a, Quantity<Unit> b) {
    return Quantity<Unit>(a.value + b.value);
}
template<typename Unit>
Quantity<Unit> operator-(Quantity<Unit> a, Quantity<Unit> b) {
    return Quantity<Unit>(a.value - b.value);
}
template<typename Unit>
Quantity<Unit> operator-(Quantity<Unit> a) { return Quantity<Unit>(-a.value); }
template<typename Unit>
Quantity<Unit> operator*(Quantity<Unit> a, float b) { return Quantity<Unit>(a.value * b); }
template<typename Unit>
Quantity<Unit> operator*(float a, Quantity<Unit> b) { return Quantity<Unit>(a * b.value); }
template<typename Unit>
Quantity<Unit> operator/(Quantity<Unit> a, float b) { return Quantity<Unit>(a.value / b); }
template<typename Unit>
float operator/(Quantity<Unit> a, Quantity<Unit> b) { return a.value / b.value; }
template<typename Unit>
bool operator<(Quantity<Unit> a, Quantity<Unit> b) { return a.value < b.value; }
template<typename Unit>
bool operator>(Quantity<Unit> a, Quantity<Unit> b) { return a.value > b.value; }
template<typename Unit>
bool operator<=(Quantity<Unit> a, Quantity<Unit> b) { return a.value <= b.value; }
template<typename Unit>
bool operator>=(Quantity<Unit> a, Quantity<Unit> b) { return a.value >= b.value; }

typedef Quantity<au::Amperes> Current;
typedef Quantity<au::Volts> Voltage;
typedef Quantity<au::Radians> Angle;
typedef Quantity<au::Seconds> Time;
typedef Quantity<au::Hertz> Frequency;
typedef Quantity<au::Celsius> Temperature;
typedef Quantity<au::NewtonMeters> Torque;
typedef Quantity<au::RadiansPerSecond> AngularVelocity;
typedef float Dimensionless;
typedef bool Boolean;

inline Current Amperes(float v) { return Current(v); }
inline Voltage Volts(float v) { return Voltage(v); }
inline Angle Radians(float v) { return Angle(v); }
inline Time Seconds(float v) { return Time(v); }
inline Frequency Hertz(float v) { return Frequency(v); }
inline Temperature Celsius(float v) { return Temperature(v); }
inline Torque NewtonMeters(float v) { return Torque(v); }
inline AngularVelocity RadiansPerSecond(float v) { return AngularVelocity(v); }

struct AbcCurrent { Current a, b, c; };
struct AbcVoltage { Voltage a, b, c; };
struct AlphaBetaCurrent { Current alpha, beta; };
struct AlphaBetaVoltage { Voltage alpha, beta; };
struct DqCurrent { Current d, q; };
struct DqVoltage { Voltage d, q; };

}  // namespace rte

namespace au {

struct Amperes { rte::Current operator()(float v) const { return rte::Current(v); } };
struct Volts { rte::Voltage operator()(float v) const { return rte::Voltage(v); } };
struct Radians { rte::Angle operator()(float v) const { return rte::Angle(v); } };
struct Seconds { rte::Time operator()(float v) const { return rte::Time(v); } };
struct Hertz { rte::Frequency operator()(float v) const { return rte::Frequency(v); } };
struct Celsius { rte::Temperature operator()(float v) const { return rte::Temperature(v); } };
struct NewtonMeters { rte::Torque operator()(float v) const { return rte::Torque(v); } };
struct RadiansPerSecond {
    rte::AngularVelocity operator()(float v) const { return rte::AngularVelocity(v); }
};

static const Amperes amperes = Amperes();
static const Volts volts = Volts();
static const Radians radians = Radians();
static const Seconds seconds = Seconds();
static const Hertz hertz = Hertz();
static const Celsius celsius_qty = Celsius();
static const NewtonMeters newton_meters = NewtonMeters();
static const RadiansPerSecond radians_per_second = RadiansPerSecond();

}  // namespace au
