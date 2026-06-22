#pragma once

#include "interpolation.hpp"
#include "rt_ptr.hpp"
#include <SC_PlugIn.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>

class Feedback {
    const size_t buffer_size_;
    const float inv_size_;
    const RTPtr<float> buffer_;
    float *const buffer_data_;
    size_t idx_ = 0;

  public:
    Feedback(World *world, size_t buffer_size)
        : buffer_size_(std::max<size_t>(1, buffer_size)),
          inv_size_(1.F / static_cast<float>(buffer_size_)),
          buffer_(rt_alloc<float>(world, buffer_size_)),
          buffer_data_(buffer_.get()) {}

    static constexpr auto two_pi = 2.F * std::numbers::pi_v<float>;

    [[nodiscard]] auto valid() const -> bool { return buffer_data_ != nullptr; }

    auto read(float x) -> float {
        const auto size = static_cast<float>(buffer_size_);
        auto idx = static_cast<float>(idx_) + x;
        idx -= size * std::floor(idx * inv_size_);
        if (idx < 0.F) idx += size;
        if (idx >= size) idx = 0.F;
        return cubic_hermite(buffer_data_, static_cast<int>(buffer_size_), idx);
    }

    void write(float x) {
        buffer_data_[idx_] = x;
        if (++idx_ >= buffer_size_) idx_ = 0;
    }
};
