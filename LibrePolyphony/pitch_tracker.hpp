#pragma once

#include "rt_ptr.hpp"
#include <SC_PlugIn.hpp>

namespace libre_polyphony {

struct YinResult {
    bool voiced = false;
    float freq = 0.F;
    float confidence = 0.F;
};

class PitchTracker {
    float sample_rate_;
    float min_freq_;
    float max_freq_;
    size_t window_samples_;
    size_t hop_samples_;
    size_t min_lag_;
    size_t max_lag_;
    size_t ring_size_;
    size_t fft_size_{0};
    RTPtr<float> ring_;
    RTPtr<float> frame_;
    RTPtr<float> diff_;
    RTPtr<float> prefix_e_;
    RTPtr<float> fft_re_;
    RTPtr<float> fft_im_;
    RTPtr<float> tw_re_;
    RTPtr<float> tw_im_;
    RTPtr<uint16_t> swaps_;
    size_t n_swaps_{0};
    float env_coeff_;
    float amp_thresh_;

    size_t ring_mask_{0};
    size_t write_pos_{0};
    size_t samples_buffered_{0};
    size_t hop_counter_{0};
    float yin_threshold_{0.15F};
    float env_sq_{0.F};

    void copy_frame();
    auto analyze() -> YinResult;

  public:
    PitchTracker(World *world, float min_freq, float max_freq,
                 float amp_thresh);

    auto valid() -> bool;
    auto push_sample(float x, YinResult &out) -> bool;
    void set_amp_thresh(float amp_thresh);
    void set_max_freq(float max_freq);
    [[nodiscard]] auto level() const -> float;
    [[nodiscard]] auto amp_thresh() const -> float;
    [[nodiscard]] auto hop_dur_seconds() const -> float;
};

} // namespace libre_polyphony
