#pragma once

#include <array>
#include <cstddef>
#include <utility>

namespace libre_polyphony {

class KeyDetector {
    float hop_dur_;
    float decay_seconds_;
    float decay_per_hop_;

    std::array<float, 12> hist_{};
    int tonic_{0};
    bool minor_{false};
    bool has_key_{false};

    [[nodiscard]] auto dot_rotated(std::array<float, 12> const &profile,
                                   int tonic, float mean_h, float mean_p) const
        -> float;
    void evaluate();

  public:
    KeyDetector(float key_decay_seconds, float hop_dur_seconds);

    void set_decay(float key_decay_seconds);
    void decay_step();
    void add_note_and_reevaluate(size_t pc);
    [[nodiscard]] auto current_key() const -> std::pair<int, bool>;
    [[nodiscard]] auto has_key() const -> bool;
};

} // namespace libre_polyphony
