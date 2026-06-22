#pragma once

#include "voice_role.hpp"
#include <array>
#include <cstdint>

namespace libre_polyphony {

enum class ChordQuality : uint8_t {
    Major = 0,
    Minor = 1,
    Diminished = 2,
    DominantSeventh = 3,
};

struct Chord {
    std::array<int, 4> pcs{};
    int size = 3;
    int degree = -1;
    int target_degree = -1;
    bool diminished = false;

    [[nodiscard]] auto contains(int pc) const -> bool;
    [[nodiscard]] auto position_of(int pc) const -> int;
    [[nodiscard]] auto same_as(Chord const &other) const -> bool;
    [[nodiscard]] auto quality() const -> ChordQuality;
};

constexpr int k_max_candidates = 4;

auto freq_to_pitch_class(float freq) -> int;

auto candidate_chords(int melody_pc, int tonic, bool minor,
                      std::array<Chord, k_max_candidates> &out) -> int;

struct Voicing {
    std::array<float, 4> freqs{};
    float cost_cents = 0.F;
};

auto choose_voicing(Chord const &chord, int melody_pc, VoiceRole input_role,
                    float melody_freq, std::array<float, 4> const &prev_voicing,
                    bool have_prev, float register_ratio) -> Voicing;

} // namespace libre_polyphony
