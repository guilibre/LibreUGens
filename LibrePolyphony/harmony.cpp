#include "harmony.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace libre_polyphony {

namespace {

constexpr std::array<float, 12> k_pc_freq_oct4 = {
    261.6256F, 277.1826F, 293.6648F, 311.1270F, 329.6276F, 349.2282F,
    369.9944F, 391.9954F, 415.3047F, 440.0000F, 466.1638F, 493.8833F,
};

constexpr std::array<int, 7> k_major_scale_semis = {0, 2, 4, 5, 7, 9, 11};
constexpr std::array<int, 7> k_minor_scale_semis = {0, 2, 3, 5, 7, 8, 10};

constexpr int k_dominant_degree = 4;
constexpr int k_subdominant_degree = 3;
constexpr int k_leading_tone = 11;
constexpr int k_minor_subtonic = 10;

constexpr int k_max_cand_per_voice = 12;

constexpr float k_max_upper_spacing_cents = 1200.F;
constexpr float k_spacing_excess_weight = 2.F;
constexpr std::array<float, 4> k_inversion_cost_cents = {
    0.F,
    150.F,
    400.F,
    400.F,
};
constexpr int k_bass_idx = 3;
constexpr float k_unison_tolerance_semis = 1e-3F;

auto mod12(int x) -> int { return ((x % 12) + 12) % 12; }

auto scale_degree_of(int pc_rel, std::array<int, 7> const &scale)
    -> std::optional<int> {
    for (int d = 0; d < 7; ++d)
        if (scale[d] == pc_rel) return d;
    return std::nullopt;
}

auto diatonic_triad(int degree, std::array<int, 7> const &scale)
    -> std::array<int, 3> {
    std::array<int, 3> t{};
    for (int k = 0; k < 3; ++k) t[k] = scale[(degree + (2 * k)) % 7];
    return t;
}

auto is_diminished(std::array<int, 3> const &triad) -> bool {
    return mod12(triad[2] - triad[0]) == 6;
}

auto make_chord(std::array<int, 3> const &rel, int tonic, int degree,
                int target_degree = -1) -> Chord {
    Chord c;
    for (int k = 0; k < 3; ++k) c.pcs[k] = mod12(tonic + rel[k]);
    c.size = 3;
    c.degree = degree;
    c.target_degree = target_degree;
    c.diminished = is_diminished(rel);
    return c;
}

auto dominant_triad() -> std::array<int, 3> { return {7, k_leading_tone, 2}; }

auto secondary_dominant(int pc_rel, int tonic, std::array<int, 7> const &scale)
    -> std::optional<Chord> {
    auto const root = mod12(pc_rel - 4);
    auto const target = scale_degree_of(mod12(root - 7), scale);
    if (!target || is_diminished(diatonic_triad(*target, scale)))
        return std::nullopt;
    return make_chord({root, mod12(root + 4), mod12(root + 7)}, tonic, -1,
                      *target);
}

auto borrowed_chord(int pc_rel, int tonic, std::array<int, 7> const &parallel)
    -> std::optional<Chord> {
    auto const deg = scale_degree_of(pc_rel, parallel);
    if (!deg) return std::nullopt;
    for (int pos = 0; pos < 3; ++pos) {
        auto const triad = diatonic_triad((*deg + 7 - (2 * pos)) % 7, parallel);
        if (!is_diminished(triad)) return make_chord(triad, tonic, -1);
    }
    return std::nullopt;
}

constexpr int k_c4_midi = 60;

auto freq_to_midi(float freq) -> float {
    return 69.F + (12.F * std::log2(freq / 440.F));
}

auto nearest_octave(int pc, VoiceRange range) -> int {
    auto const center = std::sqrt(range.min_hz * range.max_hz);
    return static_cast<int>(
        std::lround(std::log2(center / k_pc_freq_oct4[pc])));
}

struct Candidates {
    std::array<float, k_max_cand_per_voice> freq{};
    std::array<int, k_max_cand_per_voice> semis{};
    std::array<int, k_max_cand_per_voice> pc{};
    int n = 0;
};

auto collect_candidates(Chord const &chord, VoiceRange range) -> Candidates {
    Candidates c;
    constexpr auto tone_count = 3;
    for (int k = 0; k < tone_count; ++k) {
        auto const pc = chord.pcs[k];
        for (int oct = -3; oct <= 3; ++oct) {
            auto const f =
                k_pc_freq_oct4[pc] * std::exp2(static_cast<float>(oct));
            if (f >= range.min_hz && f <= range.max_hz &&
                c.n < k_max_cand_per_voice) {
                c.freq[c.n] = f;
                c.semis[c.n] = k_c4_midi + pc + (12 * oct);
                c.pc[c.n++] = pc;
            }
        }
    }
    if (c.n == 0) {
        for (int k = 0; k < tone_count; ++k) {
            auto const pc = chord.pcs[k];
            auto const oct = nearest_octave(pc, range);
            c.freq[c.n] =
                k_pc_freq_oct4[pc] * std::exp2(static_cast<float>(oct));
            c.semis[c.n] = k_c4_midi + pc + (12 * oct);
            c.pc[c.n++] = pc;
        }
    }
    return c;
}

auto interval_class(int semis) -> int { return mod12(semis); }

auto violates_parallel(std::array<float, 4> const &now,
                       std::array<int, 4> const &now_semis,
                       std::array<float, 4> const &before,
                       std::array<int, 4> const &before_semis) -> bool {
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) {
            auto const ic_prev =
                interval_class(before_semis[i] - before_semis[j]);
            if (ic_prev != 0 && ic_prev != 7) continue;
            if (interval_class(now_semis[i] - now_semis[j]) != ic_prev)
                continue;
            auto const d1 = now[i] - before[i];
            auto const d2 = now[j] - before[j];
            if (d1 != 0.F && d2 != 0.F && ((d1 > 0.F) == (d2 > 0.F)))
                return true;
        }
    return false;
}

auto shifted_range(VoiceRange base, float ratio) -> VoiceRange {
    return {.min_hz = base.min_hz * ratio, .max_hz = base.max_hz * ratio};
}

} // namespace

auto Chord::contains(int pc) const -> bool { return position_of(pc) >= 0; }

auto Chord::position_of(int pc) const -> int {
    for (int k = 0; k < size; ++k)
        if (pcs[k] == pc) return k;
    return -1;
}

auto Chord::same_as(Chord const &other) const -> bool {
    if (size != other.size) return false;
    for (int k = 0; k < size; ++k)
        if (pcs[k] != other.pcs[k]) return false;
    return true;
}

auto Chord::quality() const -> ChordQuality {
    if (size == 4) return ChordQuality::DominantSeventh;
    if (diminished) return ChordQuality::Diminished;
    return mod12(pcs[1] - pcs[0]) == 4 ? ChordQuality::Major
                                       : ChordQuality::Minor;
}

auto freq_to_pitch_class(float freq) -> int {
    auto const midi = 69.F + (12.F * std::log2(freq / 440.F));
    auto const m = static_cast<int>(std::lround(midi));
    return ((m % 12) + 12) % 12;
}

auto candidate_chords(int melody_pc, int tonic, bool minor,
                      std::array<Chord, k_max_candidates> &out) -> int {
    auto const &scale = minor ? k_minor_scale_semis : k_major_scale_semis;
    auto const &parallel = minor ? k_major_scale_semis : k_minor_scale_semis;
    auto const pc_rel = mod12(melody_pc - tonic);
    int n = 0;

    if (auto const deg = scale_degree_of(pc_rel, scale)) {
        for (int pos = 0; pos < 3; ++pos) {
            auto const root_deg = (*deg + 7 - (2 * pos)) % 7;
            auto triad = diatonic_triad(root_deg, scale);
            if (minor && root_deg == k_dominant_degree &&
                pc_rel != k_minor_subtonic)
                triad = dominant_triad();
            out[n++] = make_chord(triad, tonic, root_deg);
        }
        if (*deg == k_subdominant_degree) {
            auto c = make_chord(dominant_triad(), tonic, k_dominant_degree);
            c.pcs[3] = melody_pc;
            c.size = 4;
            out[n++] = c;
        }
        return n;
    }

    if (minor && pc_rel == k_leading_tone) {
        out[n++] = make_chord(dominant_triad(), tonic, k_dominant_degree);
        return n;
    }

    if (auto const c = secondary_dominant(pc_rel, tonic, scale)) {
        out[n++] = *c;
        return n;
    }
    if (auto const c = borrowed_chord(pc_rel, tonic, parallel)) {
        out[n++] = *c;
        return n;
    }
    out[n++] =
        make_chord({pc_rel, mod12(pc_rel + 4), mod12(pc_rel + 7)}, tonic, -1);
    return n;
}

auto choose_voicing(Chord const &chord, int melody_pc, VoiceRole input_role,
                    float melody_freq, std::array<float, 4> const &prev_voicing,
                    bool have_prev, float register_ratio) -> Voicing {
    auto const input_idx = static_cast<int>(input_role);

    std::array<VoiceRange, 4> ranges{};
    for (int i = 0; i < 4; ++i)
        ranges[i] = shifted_range(base_range_for(static_cast<VoiceRole>(i)),
                                  register_ratio);

    std::array<int, 3> free_idx{};
    int n_free = 0;
    for (int i = 0; i < 4; ++i)
        if (i != input_idx) free_idx[n_free++] = i;

    std::array<Candidates, 3> cand{};
    for (int k = 0; k < 3; ++k)
        cand[k] = collect_candidates(chord, ranges[free_idx[k]]);

    auto const melody_midi = freq_to_midi(melody_freq);
    auto const melody_semis = static_cast<int>(std::lround(melody_midi));

    auto use_prev = have_prev;
    if (have_prev) {
        for (int i = 0; i < 4; ++i) {
            if (prev_voicing[i] <= 0.F) {
                use_prev = false;
                break;
            }
        }
    }

    std::array<float, 4> prev_midi{};
    std::array<int, 4> prev_semis{};
    if (use_prev)
        for (int i = 0; i < 4; ++i) {
            prev_midi[i] = freq_to_midi(prev_voicing[i]);
            prev_semis[i] = static_cast<int>(std::lround(prev_midi[i]));
        }

    std::array<std::array<float, k_max_cand_per_voice>, 3> select_cost{};
    std::array<std::array<float, k_max_cand_per_voice>, 3> move_cost{};
    for (int k = 0; k < 3; ++k) {
        auto const voice = free_idx[k];
        auto const center = freq_to_midi(
            std::sqrt(ranges[voice].min_hz * ranges[voice].max_hz));
        for (int c = 0; c < cand[k].n; ++c) {
            auto const m = static_cast<float>(cand[k].semis[c]);
            if (use_prev) {
                move_cost[k][c] = 100.F * std::abs(m - prev_midi[voice]);
                select_cost[k][c] = move_cost[k][c];
            } else {
                select_cost[k][c] = 100.F * std::abs(m - center);
            }
        }
    }

    auto const bass_cand = n_free - 1;
    auto const root_pc = chord.pcs[0];
    auto const third_pc = chord.pcs[1];

    constexpr int k_n_stages = 4;
    std::array<float, k_n_stages> best_cost{};
    best_cost.fill(std::numeric_limits<float>::max());
    std::array<Voicing, k_n_stages> best{};

    for (int i0 = 0; i0 < cand[0].n; ++i0)
        for (int i1 = 0; i1 < cand[1].n; ++i1)
            for (int i2 = 0; i2 < cand[2].n; ++i2) {
                std::array<int, 3> const idx = {i0, i1, i2};
                std::array<float, 4> v{};
                std::array<int, 4> vs{};
                v[input_idx] = melody_freq;
                vs[input_idx] = melody_semis;
                std::array<float, 4> vm{};
                vm[input_idx] = melody_midi;
                float penalty = 0.F;
                float select = 0.F;
                float movement = 0.F;
                for (int k = 0; k < 3; ++k) {
                    auto const voice = free_idx[k];
                    v[voice] = cand[k].freq[idx[k]];
                    vs[voice] = cand[k].semis[idx[k]];
                    vm[voice] = static_cast<float>(vs[voice]);
                    select += select_cost[k][idx[k]];
                    movement += move_cost[k][idx[k]];
                }

                auto const has = [&](int pc) -> bool {
                    return melody_pc == pc || cand[0].pc[i0] == pc ||
                           cand[1].pc[i1] == pc || cand[2].pc[i2] == pc;
                };
                auto const complete = has(root_pc) && has(third_pc);
                auto const no_crossing =
                    vm[0] >= vm[1] - k_unison_tolerance_semis &&
                    vm[1] >= vm[2] - k_unison_tolerance_semis &&
                    vm[2] >= vm[3] - k_unison_tolerance_semis;
                if (!no_crossing && best_cost[3] <= select) continue;

                for (int i = 0; i < 2; ++i) {
                    auto const gap = 100.F * (vm[i] - vm[i + 1]);
                    penalty += k_spacing_excess_weight *
                               std::max(0.F, gap - k_max_upper_spacing_cents);
                }
                auto const bass_pc = input_idx == k_bass_idx
                                         ? melody_pc
                                         : cand[bass_cand].pc[idx[bass_cand]];
                auto const bass_pos = chord.position_of(bass_pc);
                penalty += k_inversion_cost_cents[bass_pos >= 0 ? bass_pos : 1];

                auto const cost = select + penalty;
                Voicing const candidate = {
                    .freqs = v,
                    .cost_cents = movement + penalty,
                };
                auto const consider = [&](int stage) -> void {
                    if (cost < best_cost[stage]) {
                        best_cost[stage] = cost;
                        best[stage] = candidate;
                    }
                };

                consider(3);
                if (!no_crossing) continue;
                consider(2);
                if (!complete) continue;
                consider(1);
                if (cost < best_cost[0] &&
                    !(use_prev &&
                      violates_parallel(v, vs, prev_voicing, prev_semis)))
                    consider(0);
            }

    for (int stage = 0; stage < k_n_stages; ++stage)
        if (best_cost[stage] < std::numeric_limits<float>::max())
            return best[stage];

    Voicing fallback;
    fallback.freqs[input_idx] = melody_freq;
    for (int k = 0; k < 3; ++k)
        fallback.freqs[free_idx[k]] =
            cand[k].n > 0 ? cand[k].freq[0] : melody_freq;
    return fallback;
}

} // namespace libre_polyphony
