const float magnitude = fabsf(Hz);
if (NPulseActive) {
    if (magnitude <= ExitHz) NPulseActive = 0.0f;
} else {
    if (magnitude >= EnterHz) NPulseActive = 1.0f;
}
UseNPulse = NPulseActive != 0.0f;
Active = NPulseActive;
FswHz = NPulseActive ? HighTimerHz : LowFswHz;
