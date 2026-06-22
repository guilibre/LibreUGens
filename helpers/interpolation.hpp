#pragma once

#include <cmath>

inline auto cubic_hermite(const float *buf, int size, float frac_idx) -> float {
    const auto floored = std::floor(frac_idx);
    const auto t = frac_idx - floored;
    auto i = static_cast<int>(floored);
    i %= size;
    if (i < 0) i += size;
    const auto p0 = buf[(i - 1 + size) % size];
    const auto p1 = buf[i];
    const auto p2 = buf[(i + 1) % size];
    const auto p3 = buf[(i + 2) % size];
    const auto m0 = 0.5F * (p2 - p0);
    const auto m1 = 0.5F * (p3 - p1);
    const auto a = (2.F * (p1 - p2)) + m0 + m1;
    const auto b = (3.F * (p2 - p1)) - (2.F * m0) - m1;
    return (((((a * t) + b) * t) + m0) * t) + p1;
}
