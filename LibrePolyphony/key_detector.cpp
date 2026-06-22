#include "key_detector.hpp"
#include <algorithm>
#include <cmath>

namespace libre_polyphony {

namespace {

constexpr float k_min_evidence = 2.F;
constexpr float k_switch_margin = 0.05F;

constexpr std::array<float, 12> k_kk_major_profile = {
    6.35F, 2.23F, 3.48F, 2.33F, 4.38F, 4.09F,
    2.52F, 5.19F, 2.39F, 3.66F, 2.29F, 2.88F,
};
constexpr std::array<float, 12> k_kk_minor_profile = {
    6.33F, 2.68F, 3.52F, 5.38F, 2.60F, 3.53F,
    2.54F, 4.75F, 3.98F, 2.69F, 3.34F, 3.17F,
};

} // namespace

KeyDetector::KeyDetector(float key_decay_seconds, float hop_dur_seconds)
    : hop_dur_(hop_dur_seconds), decay_seconds_(key_decay_seconds),
      decay_per_hop_(
          std::exp(-hop_dur_seconds / std::max(0.01F, key_decay_seconds))) {}

void KeyDetector::set_decay(float key_decay_seconds) {
    if (key_decay_seconds == decay_seconds_) return;
    decay_seconds_ = key_decay_seconds;
    decay_per_hop_ = std::exp(-hop_dur_ / std::max(0.01F, key_decay_seconds));
}

void KeyDetector::decay_step() {
    for (auto &h : hist_) h *= decay_per_hop_;
}

void KeyDetector::add_note_and_reevaluate(size_t pc) {
    hist_[pc] += 1.F;
    evaluate();
}

auto KeyDetector::current_key() const -> std::pair<int, bool> {
    return {tonic_, minor_};
}

auto KeyDetector::has_key() const -> bool { return has_key_; }

auto KeyDetector::dot_rotated(std::array<float, 12> const &profile, int tonic,
                              float mean_h, float mean_p) const -> float {
    float num = 0.F;
    for (int i = 0; i < 12; ++i) {
        const auto p = profile[(((i - tonic) % 12) + 12) % 12] - mean_p;
        const auto h = hist_[i] - mean_h;
        num += h * p;
    }
    return num;
}

void KeyDetector::evaluate() {
    float total = 0.F;
    for (auto const &h : hist_) total += h;

    if (total < k_min_evidence) return;

    const auto mean_h = total / 12.F;
    float den_h = 0.F;
    for (auto const &h : hist_) {
        const auto centered = h - mean_h;
        den_h += centered * centered;
    }

    auto profile_stats =
        [](std::array<float, 12> const &profile) -> std::pair<float, float> {
        float sum_p = 0.F;
        for (auto const p : profile) sum_p += p;
        const auto mean_p = sum_p / 12.F;
        float den_p = 0.F;
        for (auto const p : profile) {
            const auto centered = p - mean_p;
            den_p += centered * centered;
        }
        return std::pair{mean_p, den_p};
    };
    auto const [major_mean, major_den] = profile_stats(k_kk_major_profile);
    auto const [minor_mean, minor_den] = profile_stats(k_kk_minor_profile);

    auto const correlate = [&](std::array<float, 12> const &profile, int tonic,
                               float mean_p, float den_p) -> float {
        return dot_rotated(profile, tonic, mean_h, mean_p) /
               std::sqrt(std::max(den_h * den_p, 1e-9F));
    };

    int best_tonic = tonic_;
    bool best_minor = minor_;
    float best_corr = -2.F;

    for (int t = 0; t < 12; ++t) {
        const auto c_major =
            correlate(k_kk_major_profile, t, major_mean, major_den);
        const auto c_minor =
            correlate(k_kk_minor_profile, t, minor_mean, minor_den);
        if (c_major > best_corr) {
            best_corr = c_major;
            best_tonic = t;
            best_minor = false;
        }
        if (c_minor > best_corr) {
            best_corr = c_minor;
            best_tonic = t;
            best_minor = true;
        }
    }

    if (!has_key_) {
        tonic_ = best_tonic;
        minor_ = best_minor;
        has_key_ = true;
        return;
    }

    auto const current_corr =
        minor_ ? correlate(k_kk_minor_profile, tonic_, minor_mean, minor_den)
               : correlate(k_kk_major_profile, tonic_, major_mean, major_den);
    if ((best_tonic != tonic_ || best_minor != minor_) &&
        best_corr > current_corr + k_switch_margin) {
        tonic_ = best_tonic;
        minor_ = best_minor;
    }
}

} // namespace libre_polyphony
