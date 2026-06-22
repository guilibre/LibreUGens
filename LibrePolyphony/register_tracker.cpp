#include "register_tracker.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace libre_polyphony {

namespace {

constexpr float k_max_octave_shift = 1.5F;
constexpr float k_role_switch_margin_semitones = 2.F;

auto closest_role(float log2_freq) -> VoiceRole {
    auto best = VoiceRole::Soprano;
    auto best_dist = std::numeric_limits<float>::max();
    for (auto role : {
             VoiceRole::Soprano,
             VoiceRole::Alto,
             VoiceRole::Tenor,
             VoiceRole::Bass,
         }) {
        auto const dist = std::abs(log2_freq - role_log2_center(role));
        if (dist < best_dist) {
            best_dist = dist;
            best = role;
        }
    }
    return best;
}

} // namespace

RegisterTracker::RegisterTracker(float smoothing_notes) : alpha_(1.F) {
    set_smoothing(smoothing_notes);
}

void RegisterTracker::set_smoothing(float smoothing_notes) {
    alpha_ = 2.F / (std::max(1.F, smoothing_notes) + 1.F);
}

void RegisterTracker::update(float freq, bool allow_role_change) {
    auto const log2_freq = std::log2(freq);
    if (!has_data_) {
        log2_ema_ = log2_freq;
        has_data_ = true;
        role_ = closest_role(log2_ema_);
        return;
    }

    log2_ema_ += (log2_freq - log2_ema_) * alpha_;
    if (!allow_role_change) return;

    auto const current_dist = std::abs(log2_ema_ - role_log2_center(role_));
    auto const challenger = closest_role(log2_ema_);
    if (challenger != role_) {
        auto const challenger_dist =
            std::abs(log2_ema_ - role_log2_center(challenger));
        auto const margin_octaves = k_role_switch_margin_semitones / 12.F;
        if (current_dist - challenger_dist > margin_octaves) role_ = challenger;
    }
}

auto RegisterTracker::register_ratio() const -> float {
    if (!has_data_) return 1.F;
    auto const shift = std::clamp(log2_ema_ - role_log2_center(role_),
                                  -k_max_octave_shift, k_max_octave_shift);
    return std::exp2(shift);
}

auto RegisterTracker::has_data() const -> bool { return has_data_; }

auto RegisterTracker::role() const -> VoiceRole { return role_; }

} // namespace libre_polyphony
