#include "voice_role.hpp"
#include <cmath>

namespace libre_polyphony {

namespace {

constexpr VoiceRange k_soprano_range = {
    .min_hz = 220.00F,
    .max_hz = 880.00F,
};
constexpr VoiceRange k_alto_range = {
    .min_hz = 174.61F,
    .max_hz = 587.33F,
};
constexpr VoiceRange k_tenor_range = {
    .min_hz = 130.81F,
    .max_hz = 440.00F,
};
constexpr VoiceRange k_bass_range = {
    .min_hz = 82.41F,
    .max_hz = 329.63F,
};

} // namespace

auto base_range_for(VoiceRole role) -> VoiceRange {
    switch (role) {
    case VoiceRole::Soprano:
        return k_soprano_range;
    case VoiceRole::Alto:
        return k_alto_range;
    case VoiceRole::Tenor:
        return k_tenor_range;
    case VoiceRole::Bass:
        return k_bass_range;
    }
    return k_soprano_range;
}

auto role_log2_center(VoiceRole role) -> float {
    auto const r = base_range_for(role);
    return 0.5F * (std::log2(r.min_hz) + std::log2(r.max_hz));
}

} // namespace libre_polyphony
