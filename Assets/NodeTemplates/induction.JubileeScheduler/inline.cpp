const float magnitude = fabsf(Hz);
const float thresholds[7] = {
    AsyncTo21Hz, Sync21To15Hz, Sync15To9Hz, She9To7Hz,
    She7To5Hz, She5ToWide3Hz, Wide3To1Hz
};
int desired = static_cast<int>(ModeState + 0.5f);
if (desired < 0) desired = 0;
if (desired > 7) desired = 7;
while (desired < 7 && magnitude >= thresholds[desired]) ++desired;
while (desired > 0 && magnitude < thresholds[desired - 1] - HysteresisHz) --desired;
if (fabsf(Theta - PreviousTheta) > 3.14159265358979323846f) {
    ModeState = static_cast<float>(desired);
}

const int pulses[8] = {0, 21, 15, 9, 7, 5, 3, 1};
int mode = static_cast<int>(ModeState + 0.5f);
if (mode < 0) mode = 0;
if (mode > 7) mode = 7;
const float pulse_count = static_cast<float>(pulses[mode]);
PulseCount = pulse_count;
Mode = static_cast<float>(mode);
UsePattern = mode == 7;
EffectiveHz = mode == 0 ? FloorHz : pulse_count * magnitude;
if (mode == 0) TimerHz = FloorHz;
else TimerHz = fmaxf(FloorHz, pulse_count * magnitude);
PreviousTheta = Theta;
