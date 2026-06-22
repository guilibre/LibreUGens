#pragma once

#include "voice_role.hpp"

namespace libre_polyphony {

class RegisterTracker {
    float alpha_;
    float log2_ema_{0.F};
    bool has_data_{false};
    VoiceRole role_{VoiceRole::Soprano};

  public:
    explicit RegisterTracker(float smoothing_notes);

    void set_smoothing(float smoothing_notes);
    void update(float freq, bool allow_role_change);

    [[nodiscard]] auto register_ratio() const -> float;
    [[nodiscard]] auto has_data() const -> bool;
    [[nodiscard]] auto role() const -> VoiceRole;
};

} // namespace libre_polyphony
