#include "harmony.hpp"
#include "key_detector.hpp"
#include "pitch_tracker.hpp"
#include "progression.hpp"
#include "register_tracker.hpp"
#include "rt_ptr.hpp"
#include "voice_role.hpp"
#include <SC_PlugIn.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace {

using namespace libre_polyphony;

constexpr float k_onset_cents = 50.F;
constexpr float k_retrigger_cents = 1.F;
constexpr float k_max_ref_drift_cents = 35.F;
constexpr float k_ref_follow_seconds = 0.05F;
constexpr float k_attack_dip_ratio = 0.5F;
constexpr float k_attack_rise_ratio = 2.F;
constexpr float k_trough_doubling_seconds = 0.13F;
constexpr int k_n_voices = 4;
constexpr int k_outs_per_voice = 3;
constexpr int k_n_extra_outs = 6;
constexpr int k_first_extra_out = k_n_voices * k_outs_per_voice;

auto signed_cents(float f1, float f2) -> float {
    return 1200.F * std::log2(f1 / f2);
}

auto cents_between(float f1, float f2) -> float {
    return std::abs(signed_cents(f1, f2));
}

class AttackDetector {
    float trough_growth_;
    float peak_{0.F};
    float trough_{0.F};
    bool pending_{false};

  public:
    explicit AttackDetector(float hop_dur_seconds)
        : trough_growth_(
              std::exp2(hop_dur_seconds / k_trough_doubling_seconds)) {}

    void reset(float level) {
        peak_ = level;
        trough_ = level;
        pending_ = false;
    }

    void update(float level, float amp_thresh) {
        trough_ = std::min(level, trough_ * trough_growth_);
        if (trough_ < k_attack_dip_ratio * peak_ && level >= amp_thresh &&
            level > k_attack_rise_ratio * trough_)
            pending_ = true;
        if (level > peak_) {
            peak_ = level;
            trough_ = level;
        }
    }

    [[nodiscard]] auto pending() const -> bool { return pending_; }
};

class LibrePolyphony : public SCUnit {
    PitchTracker pitch_tracker_;
    KeyDetector key_detector_;
    RegisterTracker register_tracker_;
    HarmonyPlanner planner_;
    AttackDetector attack_detector_;

    float hold_time_;
    float onset_stability_;
    float max_freq_in_;

    std::array<float, k_n_voices> voicing_{};
    std::array<bool, k_n_voices> trig_pending_{};
    float gate_s_{0.F};
    float silence_time_{0.F};
    float ref_freq_{0.F};
    float ref_offset_cents_{0.F};
    float ref_follow_;
    float candidate_freq_{0.F};
    float candidate_time_{0.F};
    bool have_prev_voicing_{false};
    float confidence_{0.F};

    [[nodiscard]] auto has_fixed_key() const -> bool {
        return mNumInputs > 11 && in0(10) >= 0.F;
    }

    [[nodiscard]] auto active_key() const -> std::pair<int, bool> {
        if (!has_fixed_key()) return key_detector_.current_key();
        return {static_cast<int>(std::lround(in0(10))) % 12, in0(11) >= 0.5F};
    }

    void update_params() {
        pitch_tracker_.set_amp_thresh(in0(1));
        if (in0(3) != max_freq_in_) {
            max_freq_in_ = in0(3);
            pitch_tracker_.set_max_freq(max_freq_in_);
        }
        hold_time_ = std::max(0.F, in0(4));
        key_detector_.set_decay(in0(5));
        register_tracker_.set_smoothing(in0(6));
        onset_stability_ = std::max(0.F, in0(7));
        planner_.set_inertia(in0(8));
        planner_.set_max_chord_time(in0(9));
    }

    void write_outputs() {
        for (int v = 0; v < k_n_voices; ++v) {
            out0((v * k_outs_per_voice) + 0) = voicing_[v];
            out0((v * k_outs_per_voice) + 1) = gate_s_;
            out0((v * k_outs_per_voice) + 2) =
                (gate_s_ > 0.F && trig_pending_[v]) ? 1.F : 0.F;
        }
        auto const has_key = has_fixed_key() || key_detector_.has_key();
        auto const [tonic, minor] = active_key();
        auto const &chord = planner_.current_chord();
        out0(k_first_extra_out + 0) =
            has_key ? static_cast<float>(tonic) : -1.F;
        out0(k_first_extra_out + 1) = has_key ? (minor ? 1.F : 0.F) : -1.F;
        out0(k_first_extra_out + 2) =
            chord ? static_cast<float>(chord->pcs[0]) : -1.F;
        out0(k_first_extra_out + 3) =
            chord ? static_cast<float>(chord->quality()) : -1.F;
        out0(k_first_extra_out + 4) = confidence_;
        if (mNumOutputs >= k_first_extra_out + k_n_extra_outs)
            out0(k_first_extra_out + 5) =
                register_tracker_.has_data()
                    ? static_cast<float>(register_tracker_.role())
                    : -1.F;
    }

    void clear_outputs() {
        for (uint32 i = 0; i < mNumOutputs; ++i) out0(i) = 0.F;
    }

    void release() {
        gate_s_ = 0.F;
        ref_freq_ = 0.F;
        candidate_freq_ = 0.F;
        candidate_time_ = 0.F;
        trig_pending_.fill(false);
        have_prev_voicing_ = false;
    }

    [[nodiscard]] auto near_ref(float freq) const -> bool {
        return ref_freq_ != 0.F && std::abs(signed_cents(freq, ref_freq_) -
                                            ref_offset_cents_) <= k_onset_cents;
    }

    void follow_ref(float freq) {
        ref_offset_cents_ +=
            (signed_cents(freq, ref_freq_) - ref_offset_cents_) * ref_follow_;
        ref_offset_cents_ = std::clamp(
            ref_offset_cents_, -k_max_ref_drift_cents, k_max_ref_drift_cents);
    }

    auto detect_onset(float freq) -> bool {
        auto const hop = pitch_tracker_.hop_dur_seconds();
        if (near_ref(freq)) {
            follow_ref(freq);
            candidate_freq_ = 0.F;
            candidate_time_ = 0.F;
            return attack_detector_.pending();
        }
        if (candidate_freq_ != 0.F &&
            cents_between(freq, candidate_freq_) <= k_onset_cents) {
            candidate_time_ += hop;
        } else {
            candidate_freq_ = freq;
            candidate_time_ = hop;
        }
        if (candidate_time_ < onset_stability_) return false;
        candidate_freq_ = 0.F;
        candidate_time_ = 0.F;
        return true;
    }

    [[nodiscard]] auto ref_center() const -> float {
        return ref_freq_ * std::exp2(ref_offset_cents_ / 1200.F);
    }

    void harmonize(int melody_pc, float plan_freq, float live_freq,
                   bool trig_melody, bool trig_all) {
        auto const role_idx = static_cast<int>(register_tracker_.role());
        auto const [tonic, minor] = active_key();

        auto const prev = voicing_;
        if (auto const v =
                planner_.plan(melody_pc, plan_freq, register_tracker_.role(),
                              tonic, minor, register_tracker_.register_ratio(),
                              voicing_, have_prev_voicing_)) {
            voicing_ = *v;
            have_prev_voicing_ = true;
        } else if (!have_prev_voicing_) {
            voicing_.fill(plan_freq);
        }
        voicing_[role_idx] = live_freq;

        for (int v = 0; v < k_n_voices; ++v) {
            auto const changed =
                v == role_idx
                    ? trig_melody
                    : cents_between(voicing_[v], prev[v]) > k_retrigger_cents;
            if (trig_all || changed) trig_pending_[v] = true;
        }
    }

    void on_onset(float freq) {
        auto const was_released = gate_s_ == 0.F;
        if (ref_freq_ != 0.F)
            voicing_[static_cast<int>(register_tracker_.role())] = ref_center();
        ref_freq_ = freq;
        ref_offset_cents_ = 0.F;
        attack_detector_.reset(pitch_tracker_.level());
        gate_s_ = 1.F;

        auto const melody_pc = freq_to_pitch_class(freq);
        key_detector_.add_note_and_reevaluate(melody_pc);
        register_tracker_.update(freq, was_released);
        harmonize(melody_pc, freq, freq, true, was_released);
    }

    void on_sustain(float freq) {
        auto &melody = voicing_[static_cast<int>(register_tracker_.role())];
        melody = freq;
        auto const center = ref_center();
        auto const melody_pc = freq_to_pitch_class(center);
        auto const [tonic, minor] = active_key();
        if (!planner_.must_change(melody_pc, tonic, minor)) return;
        melody = center;
        harmonize(melody_pc, center, freq, false, false);
    }

  public:
    LibrePolyphony()
        : pitch_tracker_(mWorld, in0(2), in0(3), in0(1)),
          key_detector_(in0(5), pitch_tracker_.hop_dur_seconds()),
          register_tracker_(in0(6)), planner_(in0(8), in0(9)),
          attack_detector_(pitch_tracker_.hop_dur_seconds()),
          hold_time_(std::max(0.F, in0(4))),
          onset_stability_(std::max(0.F, in0(7))), max_freq_in_(in0(3)),
          ref_follow_(1.F - std::exp(-pitch_tracker_.hop_dur_seconds() /
                                     k_ref_follow_seconds)) {
        if (!pitch_tracker_.valid() || !isAudioRateIn(0)) {
            if (!pitch_tracker_.valid())
                Print("LibrePolyphony: not enough real-time memory, output is "
                      "silent. Raise s.options.memSize and reboot the "
                      "server.\n");
            mCalcFunc = ft->fClearUnitOutputs;
            clear_outputs();
            mDone = 1;
            return;
        }
        for (int v = 0; v < k_n_voices; ++v)
            voicing_[v] =
                std::exp2(role_log2_center(static_cast<VoiceRole>(v)));
        mCalcFunc = make_calc_function<LibrePolyphony, &LibrePolyphony::next>();
        write_outputs();
    }

    void next(int /*n_samples*/) {
        trig_pending_.fill(false);
        update_params();
        const auto *const input = in(0);
        auto const n = static_cast<size_t>(std::max(1, inBufferSize(0)));
        YinResult result;
        for (size_t i = 0; i < n; ++i) {
            uint32_t bits = 0;
            std::memcpy(&bits, input + i, sizeof(bits));
            auto const finite = (bits & 0x7F800000U) != 0x7F800000U;
            if (!pitch_tracker_.push_sample(finite ? input[i] : 0.F, result))
                continue;
            key_detector_.decay_step();
            planner_.advance(pitch_tracker_.hop_dur_seconds());
            attack_detector_.update(pitch_tracker_.level(),
                                    pitch_tracker_.amp_thresh());
            confidence_ = result.voiced ? result.confidence : 0.F;
            if (result.voiced) {
                silence_time_ = 0.F;
                if (detect_onset(result.freq)) {
                    on_onset(result.freq);
                } else if (gate_s_ != 0.F && near_ref(result.freq)) {
                    on_sustain(result.freq);
                }
            } else {
                candidate_freq_ = 0.F;
                candidate_time_ = 0.F;
                silence_time_ += pitch_tracker_.hop_dur_seconds();
                if (gate_s_ != 0.F && silence_time_ >= hold_time_) release();
            }
        }
        write_outputs();
    }
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibrePolyphony) {
    ft = inTable;
    registerUnit<LibrePolyphony>(inTable, "LibrePolyphony");
}
