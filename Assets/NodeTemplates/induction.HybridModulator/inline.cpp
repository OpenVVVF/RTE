float duty_a = SvpwmA;
float duty_b = SvpwmB;
float duty_c = SvpwmC;
if (UseNPulse) {
    constexpr float PI = 3.14159265358979323846f;
    constexpr float TWO_PI = 6.28318530717958647692f;
    constexpr float DEG_TO_RAD = 0.01745329251994329577f;
    float angles[8] = {
        Angle1 * DEG_TO_RAD, Angle2 * DEG_TO_RAD,
        Angle3 * DEG_TO_RAD, Angle4 * DEG_TO_RAD,
        Angle5 * DEG_TO_RAD, Angle6 * DEG_TO_RAD,
        Angle7 * DEG_TO_RAD, Angle8 * DEG_TO_RAD
    };
    int count = static_cast<int>(AngleCount + 0.5f);
    if (count < 0) count = 0;
    if (count > 8) count = 8;
    for (int i = 0; i < count; ++i) {
        if (!isfinite(angles[i])) angles[i] = 0.0f;
        if (angles[i] < 0.0f) angles[i] = 0.0f;
        if (angles[i] > PI * 0.5f) angles[i] = PI * 0.5f;
    }
    for (int i = 1; i < count; ++i) {
        float value = angles[i];
        int j = i;
        while (j > 0 && angles[j - 1] > value) {
            angles[j] = angles[j - 1];
            --j;
        }
        angles[j] = value;
    }
    const float offsets[3] = {PI * 0.5f, PI * 0.5f - 2.0f * PI / 3.0f,
                              PI * 0.5f + 2.0f * PI / 3.0f};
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
