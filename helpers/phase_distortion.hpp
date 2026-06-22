#pragma once

#include "interpolation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

class PhaseDistortion {
    static constexpr size_t buffer_size_ = 4;
    std::array<float, buffer_size_> buffer_data_{};
    const float attack_;
    const float release_;
    int write_pos_ = 0;
    float env_ = 0.F;

  public:
    PhaseDistortion(float attack, float release, float sr)
        : attack_(std::exp(-1.F / (std::max(0.0001F, attack) * sr))),
          release_(std::exp(-1.F / (std::max(0.0001F, release) * sr))) {}

    auto next(float x) -> float {
        buffer_data_[write_pos_] = x;
        const auto abs_x = std::abs(x);
        const auto coef = (abs_x > env_) ? attack_ : release_;
        env_ = std::clamp((coef * env_) + ((1.F - coef) * abs_x), 0.F, 1.F);
        const auto sz = static_cast<float>(buffer_size_);
        auto read_frac = static_cast<float>(write_pos_) + (x * env_ * sz) + 1.F;
        read_frac -= sz * std::floor(read_frac / sz);
        if (read_frac >= sz || read_frac < 0.F) read_frac = 0.F;
        if (std::cmp_greater_equal(++write_pos_, buffer_size_)) write_pos_ = 0;
        return cubic_hermite(buffer_data_.data(), buffer_size_, read_frac);
    }
};
