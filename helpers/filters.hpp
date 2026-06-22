#pragma once

#include "rt_ptr.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

class BiQuad {
    const float sample_rate;
    const float a1, a2, b0, b1, b2;
    float s1 = 0.F, s2 = 0.F;

    struct Coeffs {
        float a0, a1, a2, cos_w0;
    };

    static auto clamp_freq(float f0, float sr) -> float {
        return std::clamp(f0, 1e-4F * sr, 0.49F * sr);
    }

    static auto clamp_q(float Q) -> float { return std::max(Q, 1e-3F); }

    static auto base_coeffs(float f0, float Q, float sr) -> Coeffs {
        Q = clamp_q(Q);
        const auto w0 =
            2.F * std::numbers::pi_v<float> * clamp_freq(f0, sr) / sr;
        float sw0 = 0.F;
        float cw0 = 0.F;
        sincosf(w0, &sw0, &cw0);
        const auto alpha = sw0 / (2.F * Q);
        return {
            .a0 = 1.F + alpha,
            .a1 = -2.F * cw0,
            .a2 = 1.F - alpha,
            .cos_w0 = cw0,
        };
    }

  public:
    BiQuad(float a1, float a2, float b0, float b1, float b2, float sr)
        : sample_rate(sr), a1(a1), a2(a2), b0(b0), b1(b1), b2(b2) {}

    [[nodiscard]] auto group_delay(float f) const -> float {
        const auto w = 2.F * std::numbers::pi_v<float> * f / sample_rate;
        float sw = 0.F;
        float cw = 0.F;
        sincosf(w, &sw, &cw);
        const float z1r = cw;
        const float z1i = -sw;
        const float z2r = (cw * cw) - (sw * sw);
        const float z2i = -2.F * cw * sw;
        const auto nr = b0 + (b1 * z1r) + (b2 * z2r);
        const auto ni = (b1 * z1i) + (b2 * z2i);
        const auto dr = 1.F + (a1 * z1r) + (a2 * z2r);
        const auto di = (a1 * z1i) + (a2 * z2i);
        const auto qnr = (b1 * z1r) + (2.F * b2 * z2r);
        const auto qni = (b1 * z1i) + (2.F * b2 * z2i);
        const auto qdr = (a1 * z1r) + (2.F * a2 * z2r);
        const auto qdi = (a1 * z1i) + (2.F * a2 * z2i);
        const auto n_mag = (nr * nr) + (ni * ni);
        const auto d_mag = (dr * dr) + (di * di);
        const auto num_part =
            n_mag > 1e-20F ? ((qnr * nr) + (qni * ni)) / n_mag : 0.F;
        const auto den_part =
            d_mag > 1e-20F ? ((qdr * dr) + (qdi * di)) / d_mag : 0.F;
        return num_part - den_part;
    }

    static auto make_allpass(float f0, float Q, float sr) -> BiQuad {
        auto [a0, a1, a2, _] = base_coeffs(f0, Q, sr);
        return {
            a1 / a0, a2 / a0, a2 / a0, a1 / a0, 1.F, sr,
        };
    }

    static auto make_lowpass(float f0, float Q, float sr) -> BiQuad {
        Q = clamp_q(Q);
        auto [a0, a1, a2, cw0] = base_coeffs(f0, Q, sr);
        const auto b0 = 0.5F * (1.F - cw0);
        const auto q2 = Q * Q;
        const auto norm = a0 * (q2 > 0.25F ? q2 / sqrtf(q2 - 0.25F) : 1.F);
        return {
            a1 / a0, a2 / a0, b0 / norm, (2.F * b0) / norm, b0 / norm, sr,
        };
    }

    static auto make_bandpass(float f0, float Q, float sr) -> BiQuad {
        Q = clamp_q(Q);
        auto [a0, a1, a2, _] = base_coeffs(f0, Q, sr);
        const auto w0 =
            2.F * std::numbers::pi_v<float> * clamp_freq(f0, sr) / sr;
        const auto b0 = sinf(w0) / (2.F * Q);
        return {a1 / a0, a2 / a0, b0 / a0, 0.F, -b0 / a0, sr};
    }

    static auto make_highpass(float f0, float Q, float sr) -> BiQuad {
        Q = clamp_q(Q);
        auto [a0, a1, a2, cw0] = base_coeffs(f0, Q, sr);
        const auto b0 = 0.5F * (1.F + cw0);
        const auto q2 = Q * Q;
        const auto norm = a0 * (q2 > 0.25F ? q2 / sqrtf(q2 - 0.25F) : 1.F);
        return {
            a1 / a0, a2 / a0, b0 / norm, -(2.F * b0) / norm, b0 / norm, sr,
        };
    }

    auto next(float x) -> float {
        const auto y = (b0 * x) + s1;
        s1 = (b1 * x) - (a1 * y) + s2;
        s2 = (b2 * x) - (a2 * y);
        return y;
    }
};

inline auto seconds_to_samples(float seconds, float sr) -> size_t {
    constexpr auto k_max_samples = 1UL << 24;
    const auto samples = static_cast<double>(seconds) * static_cast<double>(sr);
    if (!(samples >= 1.0)) return 1;
    return static_cast<size_t>(
        std::min(samples, static_cast<double>(k_max_samples)));
}

class DelayAllpass {
    const float g_;
    const float decay_;
    const size_t buffer_size_;
    const RTPtr<float> buffer_;
    float *const buffer_data_;
    int idx = 0;

  public:
    DelayAllpass(World *world, float sharpness, float decay, float delay,
                 float sr)
        : g_(std::clamp(sharpness, 0.0001F, 0.9999F)),
          decay_(std::clamp(decay, 0.F, 1.F)),
          buffer_size_(seconds_to_samples(delay, sr)),
          buffer_(rt_alloc<float>(world, buffer_size_)),
          buffer_data_(buffer_.get()) {}

    [[nodiscard]] auto valid() const -> bool { return buffer_data_ != nullptr; }

    auto next(float x) -> float {
        const auto delayed = buffer_data_[idx];
        const auto v = x + (g_ * delayed);
        buffer_data_[idx] = decay_ * v;
        if (std::cmp_equal(++idx, buffer_size_)) idx = 0;
        return delayed - (g_ * v);
    }
};
