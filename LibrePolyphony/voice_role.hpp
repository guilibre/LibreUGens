#pragma once

#include <cstdint>

namespace libre_polyphony {

enum class VoiceRole : uint8_t { Soprano = 0, Alto = 1, Tenor = 2, Bass = 3 };

struct VoiceRange {
    float min_hz, max_hz;
};

auto base_range_for(VoiceRole role) -> VoiceRange;
auto role_log2_center(VoiceRole role) -> float;

} // namespace libre_polyphony
