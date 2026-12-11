float duty_a = SvpwmA;
float duty_b = SvpwmB;
float duty_c = SvpwmC;
const float vdc = V_Dc.in(au::volts);
const float valpha = V_Alpha.in(au::volts);
const float vbeta = V_Beta.in(au::volts);
const float magnitude = sqrtf(valpha * valpha + vbeta * vbeta);
const float modulation = vdc > 1.0f ? magnitude * 1.7320508075688772f / vdc : 0.0f;
Modulation = modulation;
AngleCount = 0.0f;
if (UsePattern && vdc > 1.0f) {
    constexpr float PI = 3.14159265358979323846f;
    constexpr float TWO_PI = 6.28318530717958647692f;
    const int pulses = static_cast<int>(PulseCount + 0.5f);
    float angles[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const int count = platform_she_angles(static_cast<uint8_t>(pulses), modulation, angles);
    AngleCount = static_cast<float>(count);
    const float base = platform_she_phase_offset(static_cast<uint8_t>(pulses));
    const float offsets[3] = {base, base - 2.0f * PI / 3.0f, base + 2.0f * PI / 3.0f};
    float duties[3];
    for (int phase = 0; phase < 3; ++phase) {
        float theta = fmodf(Theta + offsets[phase], TWO_PI);
        if (theta < 0.0f) theta += TWO_PI;
        bool high = theta < PI;
        float quarter = high ? theta : theta - PI;
        if (quarter > PI * 0.5f) quarter = PI - quarter;
        for (int i = 0; i < count; ++i) {
            if (quarter >= angles[i]) high = !high;
        }
        duties[phase] = high ? 100.0f : 0.0f;
    }
    duty_a = duties[0];
    duty_b = duties[1];
    duty_c = duties[2];
}
Duty_A = duty_a;
Duty_B = duty_b;
Duty_C = duty_c;
