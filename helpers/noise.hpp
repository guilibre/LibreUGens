#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>

class Perlin {
    static constexpr size_t k_period = 256;
    static constexpr float k_x_inc = 0.01F;

    std::array<uint8_t, 2 * k_period> perm_{};
    float x_ = 0.F;

  public:
    explicit Perlin(uint32_t seed) {
        std::array<uint8_t, k_period> p{};
        std::ranges::iota(p, uint8_t{0});
        auto state = seed | 1U;
        for (size_t i = k_period - 1; i > 0; --i) {
            state ^= state << 13U;
            state ^= state >> 17U;
            state ^= state << 5U;
            std::swap(p[i], p[state % (i + 1)]);
        }
        std::ranges::copy(p, perm_.begin());
        std::ranges::copy(p, perm_.begin() + k_period);
    }

    auto next() -> float {
        constexpr auto fade = [](float t) -> float {
            return t * t * t * ((t * ((t * 6.F) - 15.F)) + 10.F);
        };
        constexpr auto grad = [](int hash, float t) -> float {
            return (hash & 1) ? t : -t;
        };

        const auto xi = static_cast<int>(x_);
        const auto xf = x_ - static_cast<float>(xi);
        const auto u = fade(xf);

        const auto a = grad(perm_[xi], xf);
        const auto b = grad(perm_[xi + 1], xf - 1.F);
        const auto result = (a + (u * (b - a))) * 2.F;

        x_ += k_x_inc;
        if (x_ >= static_cast<float>(k_period))
            x_ -= static_cast<float>(k_period);
        return result;
    }
};
