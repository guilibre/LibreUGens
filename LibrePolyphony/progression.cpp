#include "progression.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace libre_polyphony {

namespace {

enum class Function : uint8_t { Tonic = 0, Subdominant = 1, Dominant = 2 };

constexpr std::array<float, 7> k_major_degree_cost = {
    0.F, 0.6F, 1.2F, 0.2F, 0.2F, 0.5F, 2.F,
};
constexpr std::array<float, 7> k_minor_degree_cost = {
    0.F, 2.F, 0.8F, 0.3F, 0.2F, 0.5F, 0.8F,
};
constexpr float k_chromatic_cost = 0.8F;
constexpr float k_diminished_cost = 2.F;
constexpr float k_seventh_extra_cost = 0.1F;

constexpr std::array<std::array<float, 3>, 3> k_transition_cost = {
    {
        {0.1F, 0.F, 0.F},
        {0.3F, 0.1F, 0.F},
        {0.F, 0.8F, 0.2F},
    },
};
constexpr float k_unresolved_secondary_cost = 0.6F;
constexpr float k_unresolved_seventh_cost = 0.8F;

constexpr std::array<float, 4> k_position_cost = {0.F, 0.1F, 0.25F, 0.F};

constexpr float k_cents_per_cost_unit = 600.F;

auto function_of(int degree) -> Function {
    switch (degree) {
    case 0:
    case 2:
    case 5:
        return Function::Tonic;
    case 1:
    case 3:
        return Function::Subdominant;
    default:
        return Function::Dominant;
    }
}

auto degree_cost(Chord const &c, bool minor) -> float {
    if (c.diminished) return k_diminished_cost;
    if (c.degree < 0) return k_chromatic_cost;
    auto const base =
        minor ? k_minor_degree_cost[c.degree] : k_major_degree_cost[c.degree];
    return base + (c.size == 4 ? k_seventh_extra_cost : 0.F);
}

} // namespace

HarmonyPlanner::HarmonyPlanner(float inertia, float max_chord_time)
    : inertia_(std::max(0.F, inertia)),
      max_chord_time_(std::max(0.F, max_chord_time)) {}

void HarmonyPlanner::set_inertia(float inertia) {
    inertia_ = std::max(0.F, inertia);
}

void HarmonyPlanner::set_max_chord_time(float max_chord_time) {
    max_chord_time_ = std::max(0.F, max_chord_time);
}

void HarmonyPlanner::advance(float dt) { chord_time_ += dt; }

auto HarmonyPlanner::expired() const -> bool {
    return max_chord_time_ > 0.F && chord_time_ >= max_chord_time_;
}

auto HarmonyPlanner::must_change(int melody_pc, int tonic, bool minor) const
    -> bool {
    if (!current_ || !expired()) return false;
    std::array<Chord, k_max_candidates> cands{};
    return candidate_chords(melody_pc, tonic, minor, cands) > 1;
}

auto HarmonyPlanner::current_chord() const -> std::optional<Chord> const & {
    return current_;
}

auto HarmonyPlanner::plan(int melody_pc, float melody_freq, VoiceRole role,
                          int tonic, bool minor, float register_ratio,
                          std::array<float, 4> const &prev_voicing,
                          bool have_prev)
    -> std::optional<std::array<float, 4>> {
    std::array<Chord, k_max_candidates> cands{};
    auto const n = candidate_chords(melody_pc, tonic, minor, cands);
    if (n == 0) return std::nullopt;

    auto const same_key =
        current_ && current_tonic_ == tonic && current_minor_ == minor;
    auto const chord_expired = expired();

    auto transition_cost = [&](Chord const &next) -> float {
        if (!same_key) return 0.F;
        auto const &cur = *current_;
        float cost = 0.F;
        if (cur.target_degree >= 0 && next.degree != cur.target_degree)
            cost += k_unresolved_secondary_cost;
        if (cur.size == 4 &&
            (next.degree < 0 || function_of(next.degree) != Function::Tonic))
            cost += k_unresolved_seventh_cost;
        if (cur.degree >= 0 && next.degree >= 0)
            cost +=
                k_transition_cost[static_cast<int>(function_of(cur.degree))]
                                 [static_cast<int>(function_of(next.degree))];
        return cost;
    };

    float best_cost = std::numeric_limits<float>::max();
    int best_idx = -1;
    Voicing best_voicing;
    for (int i = 0; i < n; ++i) {
        auto const &c = cands[i];
        auto const keeps = current_ && c.same_as(*current_);
        if (keeps && chord_expired && n > 1) continue;

        auto const v = choose_voicing(c, melody_pc, role, melody_freq,
                                      prev_voicing, have_prev, register_ratio);
        auto const melody_pos = c.position_of(melody_pc);
        auto const position_cost =
            melody_pos >= 0 && std::cmp_less(melody_pos, k_position_cost.size())
                ? k_position_cost[melody_pos]
                : 0.25F;
        float cost = degree_cost(c, minor) + position_cost +
                     (v.cost_cents / k_cents_per_cost_unit);
        cost += keeps ? -inertia_ : transition_cost(c);

        if (cost < best_cost) {
            best_cost = cost;
            best_idx = i;
            best_voicing = v;
        }
    }

    if (best_idx < 0) return std::nullopt;
    auto const &chosen = cands[best_idx];
    if (!current_ || !chosen.same_as(*current_)) chord_time_ = 0.F;
    current_ = chosen;
    current_tonic_ = tonic;
    current_minor_ = minor;
    return best_voicing.freqs;
}

} // namespace libre_polyphony
