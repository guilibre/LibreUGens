#pragma once

#include "harmony.hpp"
#include "voice_role.hpp"
#include <array>
#include <optional>

namespace libre_polyphony {

class HarmonyPlanner {
    float inertia_;
    float max_chord_time_;

    std::optional<Chord> current_;
    int current_tonic_{0};
    bool current_minor_{false};
    float chord_time_{0.F};

    [[nodiscard]] auto expired() const -> bool;

  public:
    HarmonyPlanner(float inertia, float max_chord_time);

    void set_inertia(float inertia);
    void set_max_chord_time(float max_chord_time);
    void advance(float dt);
    [[nodiscard]] auto must_change(int melody_pc, int tonic, bool minor) const
        -> bool;
    [[nodiscard]] auto current_chord() const -> std::optional<Chord> const &;

    auto plan(int melody_pc, float melody_freq, VoiceRole role, int tonic,
              bool minor, float register_ratio,
              std::array<float, 4> const &prev_voicing, bool have_prev)
        -> std::optional<std::array<float, 4>>;
};

} // namespace libre_polyphony
