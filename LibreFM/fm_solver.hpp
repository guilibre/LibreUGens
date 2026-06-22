#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <numbers>

namespace libre_fm {

struct SolveStats {
    int evals = 0;
};

class FeedbackSolver {
    static constexpr size_t k_max_breaks = 256;
    static constexpr int k_max_iter = 60;
    static constexpr double k_tol = 1e-12;

    std::array<double, k_max_breaks> b_{};
    std::array<double, k_max_breaks> gb_{};
    std::array<bool, k_max_breaks> have_gb_{};

    static auto g(double y, double phase, double m) -> double {
        return y - std::sin(phase + (m * y));
    }

    static auto root_in(double lo, double hi, double g_lo, double g_hi,
                        double start, double phase, double m, SolveStats &st)
        -> double {
        if (g_lo == 0.0) return lo;
        if (g_hi == 0.0) return hi;
        auto const rising = g_lo < 0.0;
        auto y = std::clamp(start, lo, hi);
        for (int k = 0; k < k_max_iter; ++k) {
            double s = 0.0;
            double c = 0.0;
            __builtin_sincos(phase + (m * y), &s, &c);
            ++st.evals;
            auto const gy = y - s;
            if (gy == 0.0) return y;
            if ((gy < 0.0) == rising)
                lo = y;
            else
                hi = y;
            auto const dg = 1.0 - (m * c);
            auto const d2g = m * m * s;
            auto const den = (2.0 * dg * dg) - (gy * d2g);
            auto next = den != 0.0 ? y - (2.0 * gy * dg / den) : lo;
            if (next <= lo || next >= hi) next = 0.5 * (lo + hi);
            if (std::abs(next - y) < k_tol || hi - lo < k_tol) return next;
            y = next;
        }
        return 0.5 * (lo + hi);
    }

    auto collect_breaks(double phase, double m) -> size_t {
        size_t n = 0;
        b_[n++] = -1.0;
        auto const inv_m = 1.0 / m;
        if (std::abs(inv_m) < 1.0) {
            constexpr auto two_pi = 2.0 * std::numbers::pi;
            auto const a = std::acos(inv_m);
            auto const u_lo = phase - std::abs(m);
            auto const u_hi = phase + std::abs(m);
            auto const k_lo =
                static_cast<long>(std::floor((u_lo - a) / two_pi));
            auto const k_hi = static_cast<long>(std::ceil((u_hi + a) / two_pi));
            for (long k = k_lo; k <= k_hi; ++k)
                for (auto const sign : {-1.0, 1.0}) {
                    auto const u =
                        (sign * a) + (two_pi * static_cast<double>(k));
                    if (u <= u_lo || u >= u_hi) continue;
                    if (n + 1 >= k_max_breaks) return 0;
                    b_[n++] = (u - phase) * inv_m;
                }
            std::sort(b_.begin() + 1, b_.begin() + static_cast<long>(n));
        }
        b_[n++] = 1.0;
        return n;
    }

  public:
    auto solve(double phase, double m, double prev_y) -> double {
        SolveStats st;
        return solve(phase, m, prev_y, st);
    }

    auto solve(double phase, double m, double prev_y, SolveStats &st)
        -> double {
        prev_y = std::clamp(prev_y, -1.0, 1.0);
        if (m == 0.0) return std::sin(phase);

        auto const start = std::sin(phase + (m * prev_y));
        ++st.evals;
        if (std::abs(m) <= 1.0)
            return root_in(-1.0, 1.0, -1.0, 1.0, start, phase, m, st);

        auto const n = collect_breaks(phase, m);
        if (n <= 2) return root_in(-1.0, 1.0, -1.0, 1.0, start, phase, m, st);
        std::fill_n(have_gb_.begin(), n, false);
        gb_[0] = -1.0;
        gb_[n - 1] = 1.0;
        have_gb_[0] = have_gb_[n - 1] = true;
        auto g_at = [&](size_t i) -> double {
            if (!have_gb_[i]) {
                gb_[i] = g(b_[i], phase, m);
                have_gb_[i] = true;
                ++st.evals;
            }
            return gb_[i];
        };

        size_t home = 0;
        while (home + 2 < n && b_[home + 1] <= prev_y) ++home;

        auto best = 0.0;
        auto best_dist = std::numeric_limits<double>::max();
        auto try_interval = [&](size_t i) -> void {
            auto const g_lo = g_at(i);
            auto const g_hi = g_at(i + 1);
            if ((g_lo > 0.0 && g_hi > 0.0) || (g_lo < 0.0 && g_hi < 0.0))
                return;
            auto const guess = i == home ? start : 0.5 * (b_[i] + b_[i + 1]);
            auto const r =
                root_in(b_[i], b_[i + 1], g_lo, g_hi, guess, phase, m, st);
            auto const d = std::abs(r - prev_y);
            if (d < best_dist) {
                best_dist = d;
                best = r;
            }
        };

        try_interval(home);
        auto left = static_cast<long>(home) - 1;
        auto right = home + 1;
        while (left >= 0 || right + 1 < n) {
            auto const d_left = left >= 0 ? prev_y - b_[left + 1]
                                          : std::numeric_limits<double>::max();
            auto const d_right = right + 1 < n
                                     ? b_[right] - prev_y
                                     : std::numeric_limits<double>::max();
            if (std::min(d_left, d_right) >= best_dist) break;
            if (d_left <= d_right) {
                try_interval(static_cast<size_t>(left));
                --left;
            } else {
                try_interval(right);
                ++right;
            }
        }
        return best;
    }
};

} // namespace libre_fm
