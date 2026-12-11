const float magnitude = fabsf(Hz);
if (SyncActive) {
    if (magnitude <= ExitHz) {
        SyncActive = 0.0f;
        PulseState = 15.0f;
    }
} else if (magnitude >= EnterHz) {
    SyncActive = 1.0f;
    PulseState = 15.0f;
}

if (SyncActive) {
    float desired = 15.0f;
    if (magnitude >= FloorHz) desired = 1.0f;
    else if (magnitude * 3.0f >= FloorHz) desired = 3.0f;
    else if (magnitude * 7.0f >= FloorHz) desired = 7.0f;
    if (fabsf(Theta - PreviousTheta) > 3.14159265358979323846f) {
        PulseState = desired;
    }
} else {
    PulseState = 15.0f;
}

FswHz = SyncActive ? PulseState * magnitude : FloorHz;
if (FswHz < FloorHz) FswHz = FloorHz;
PulseCount = PulseState;
Active = SyncActive;
PreviousTheta = Theta;
