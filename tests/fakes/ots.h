#pragma once

inline float
OTS_CalculateTemp() {
    return 25.0f;
}

inline void (*fake_ots_callback)() = nullptr;

inline void
OtsInitConfig(void (*callback)()) {
    fake_ots_callback = callback;
}

inline void
OtsStart() {}
