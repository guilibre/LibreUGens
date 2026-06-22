#include "filters.hpp"
#include "rt_ptr.hpp"
#include <SC_PlugIn.hpp>
#include <algorithm>
#include <array>

namespace {

class String {
    static constexpr size_t delay_num_ = 4;
    const size_t oversampling_;
    const float undersampling_;
    const float sr_;
    const float min_freq_;
    const size_t max_len_;

    RTPtr<float> buffer_;
    std::array<float *, delay_num_> dl_buf_;
    std::array<size_t, delay_num_> dl_len_ = {2, 2, 2, 2};
    std::array<size_t, delay_num_> dl_idx_ = {};
    std::array<RTPtr<BiQuad>, delay_num_> filters_;
    std::array<size_t, delay_num_> filter_num_ = {};

    float cached_freq_ = -1.F;
    float cached_pick_ = -1.F;
    float cached_base_ = 0.F;

  public:
    struct FilterParams {
        float *const *inputs = nullptr;
        int first = 0;
        size_t count = 0;

        [[nodiscard]] auto freq(size_t i) const -> float {
            return *inputs[first + (2 * static_cast<int>(i))];
        }
        [[nodiscard]] auto q(size_t i) const -> float {
            return *inputs[first + (2 * static_cast<int>(i)) + 1];
        }
    };

    [[nodiscard]] auto valid() const -> bool {
        return static_cast<bool>(buffer_);
    }

    String(World *world, size_t oversampling, float min_freq,
           std::array<FilterParams, delay_num_> params)
        : oversampling_(oversampling),
          undersampling_(1.F / static_cast<float>(oversampling_)),
          sr_(static_cast<float>(oversampling_) *
              static_cast<float>(world->mSampleRate)),
          min_freq_(std::max(1.F, min_freq)),
          max_len_(static_cast<size_t>(std::clamp(
              static_cast<double>(sr_) / (2.0 * static_cast<double>(min_freq_)),
              2.0, static_cast<double>(1UL << 22)))),
          buffer_(rt_alloc<float>(world, delay_num_ * max_len_)),
          dl_buf_({
              buffer_ ? buffer_.get() : nullptr,
              buffer_ ? buffer_.get() + max_len_ : nullptr,
              buffer_ ? buffer_.get() + (2 * max_len_) : nullptr,
              buffer_ ? buffer_.get() + (3 * max_len_) : nullptr,
          }),
          filters_{
              RTPtr<BiQuad>{nullptr, RTDeleter<BiQuad>{world}},
              RTPtr<BiQuad>{nullptr, RTDeleter<BiQuad>{world}},
              RTPtr<BiQuad>{nullptr, RTDeleter<BiQuad>{world}},
              RTPtr<BiQuad>{nullptr, RTDeleter<BiQuad>{world}},
          } {
        if (!buffer_) return;

        const std::array<BiQuad (*)(float, float, float), delay_num_> make_fn =
            {
                BiQuad::make_allpass,
                BiQuad::make_lowpass,
                BiQuad::make_allpass,
                BiQuad::make_lowpass,
        };

        for (size_t s = 0; s < delay_num_; ++s) {
            auto const count = params[s].count;
            if (count == 0) continue;
            filters_[s] = rt_alloc<BiQuad>(world, count);
            if (!filters_[s]) {
                buffer_ = nullptr;
                return;
            }
            filter_num_[s] = count;
            for (size_t i = 0; i < count; ++i)
                new (&filters_[s].get()[i])
                    BiQuad(make_fn[s](params[s].freq(i), params[s].q(i), sr_));
        }
    }

    void update_lengths(float freq, float pick_pos) {
        if (freq == cached_freq_ && pick_pos == cached_pick_) return;
        if (freq != cached_freq_) {
            auto gd = 0.F;
            for (size_t s = 0; s < delay_num_; ++s)
                for (size_t k = 0; k < filter_num_[s]; ++k)
                    gd += filters_[s].get()[k].group_delay(freq);
            cached_base_ = (sr_ / (2.F * freq)) - (gd / 2.F);
            cached_freq_ = freq;
        }
        cached_pick_ = pick_pos;
        const auto base = cached_base_;
        auto clamp = [&](auto d) -> size_t {
            return std::min(static_cast<size_t>(std::max(2.F, d)), max_len_);
        };
        dl_len_[0] = dl_len_[1] = clamp((1.F - pick_pos) * base);
        dl_len_[2] = dl_len_[3] = clamp(pick_pos * base);
        for (size_t s = 0; s < delay_num_; ++s) dl_idx_[s] %= dl_len_[s];
    }

    auto next(float excitation, float attenuation) -> float {
        auto out_raw = 0.F;
        for (size_t j = 0; j < oversampling_; ++j) {
            const std::array<float, delay_num_> raw = {
                dl_buf_[0][dl_idx_[0]],
                dl_buf_[1][dl_idx_[1]],
                dl_buf_[2][dl_idx_[2]],
                dl_buf_[3][dl_idx_[3]],
            };
            constexpr std::array<int, delay_num_> src = {3, 0, 1, 2};
            std::array<float, delay_num_> flt = {};
            for (size_t s = 0; s < delay_num_; ++s) {
                float v = raw[src[s]];
                for (size_t k = 0; k < filter_num_[s]; ++k)
                    v = filters_[s].get()[k].next(v);
                flt[s] = v;
            }
            dl_buf_[0][dl_idx_[0]] = attenuation * (excitation + flt[0]);
            dl_buf_[1][dl_idx_[1]] = attenuation * (-flt[1]);
            dl_buf_[2][dl_idx_[2]] = attenuation * (excitation + flt[2]);
            dl_buf_[3][dl_idx_[3]] = attenuation * (-flt[3]);
            out_raw += 0.5F * (flt[0] + flt[1]);
            for (size_t s = 0; s < delay_num_; ++s)
                if (++dl_idx_[s] >= dl_len_[s]) dl_idx_[s] = 0;
        }
        return out_raw * undersampling_;
    }
};

class Body {
    const size_t mode_num_;
    RTPtr<BiQuad> modes_;
    RTPtr<float> amps_;

  public:
    Body(World *world, size_t count, float sr, float *const *inputs, int first)
        : mode_num_(count),
          modes_(count > 0 ? rt_alloc<BiQuad>(world, count)
                           : RTPtr<BiQuad>{nullptr, RTDeleter<BiQuad>{world}}),
          amps_(count > 0 ? rt_alloc<float>(world, count)
                          : RTPtr<float>{nullptr, RTDeleter<float>{world}}) {
        if (!valid()) return;
        for (size_t i = 0; i < count; ++i) {
            auto const base = first + (3 * static_cast<int>(i));
            new (&modes_.get()[i]) BiQuad(
                BiQuad::make_bandpass(*inputs[base], *inputs[base + 1], sr));
            amps_.get()[i] = *inputs[base + 2];
        }
    }

    [[nodiscard]] auto valid() const -> bool {
        return mode_num_ == 0 || (modes_ && amps_);
    }

    auto process(float x) -> float {
        if (mode_num_ == 0) return x;
        auto out = 0.F;
        for (size_t i = 0; i < mode_num_; ++i)
            out += amps_.get()[i] * modes_.get()[i].next(x);
        return out;
    }
};

class LibrePluck : public SCUnit {
    int body_start_ = 0;
    String pluck_;
    Body body_;

    void next(int n_samples) {
        const auto *in_buf = in(0);
        const auto *freq_buf = in(1);
        const auto *att_buf = in(2);
        const auto *pick_buf = in(4);
        const ptrdiff_t freq_stride = isAudioRateIn(1) ? 1 : 0;
        const ptrdiff_t att_stride = isAudioRateIn(2) ? 1 : 0;
        const ptrdiff_t pick_stride = isAudioRateIn(4) ? 1 : 0;
        auto *out_buf = out(0);
        for (int i = 0; i < n_samples; ++i) {
            pluck_.update_lengths(freq_buf[i * freq_stride],
                                  pick_buf[i * pick_stride]);
            const auto x = pluck_.next(in_buf[i], att_buf[i * att_stride]);
            out_buf[i] = x + body_.process(x);
        }
    }

    auto build_pluck() -> String {
        const auto total_inputs = static_cast<int>(mNumInputs);
        auto read_input = [&](int index, float fallback) -> float {
            if (index < 0 || index >= total_inputs || mInBuf[index] == nullptr)
                return fallback;
            return mInBuf[index][0];
        };
        const auto raw_oversampling = read_input(5, 4.F);
        const auto oversampling =
            static_cast<size_t>(std::clamp(raw_oversampling, 1.F, 16.F));
        const auto raw_min_freq = read_input(3, 20.F);
        const auto min_freq = std::max(1.F, raw_min_freq);

        int idx = 10;
        auto remaining_for_filters = std::max(0, total_inputs - 11);
        std::array<String::FilterParams, 4> params{};
        for (int s = 0; s < 4; ++s) {
            auto count = 0;
            const auto raw = read_input(6 + s, 0.F);
            if (raw > 0.F) {
                const auto max_count = remaining_for_filters / 2;
                count =
                    static_cast<double>(raw) >= static_cast<double>(max_count)
                        ? max_count
                        : static_cast<int>(raw);
            }
            params[s] = {
                .inputs = mInBuf,
                .first = idx,
                .count = static_cast<size_t>(count),
            };
            idx += 2 * count;
            remaining_for_filters -= 2 * count;
        }
        body_start_ = idx;

        return {mWorld, oversampling, min_freq, params};
    }

    auto build_body() -> Body {
        const auto sr = static_cast<float>(mWorld->mSampleRate);
        const auto total_inputs = static_cast<int>(mNumInputs);
        if (body_start_ < 0 || body_start_ >= total_inputs)
            return {mWorld, 0, sr, mInBuf, 0};
        const auto max_modes = static_cast<size_t>(
            std::max(0, (total_inputs - body_start_ - 1) / 3));
        auto count = size_t{0};
        const auto raw =
            mInBuf[body_start_] != nullptr ? mInBuf[body_start_][0] : 0.F;
        if (raw > 0.F)
            count = static_cast<double>(raw) >= static_cast<double>(max_modes)
                        ? max_modes
                        : static_cast<size_t>(raw);

        return {mWorld, count, sr, mInBuf, body_start_ + 1};
    }

  public:
    LibrePluck() : pluck_(build_pluck()), body_(build_body()) {
        if (!pluck_.valid() || !body_.valid()) {
            mCalcFunc = ft->fClearUnitOutputs;
            ClearUnitOutputs(this, 1);
            mDone = 1;
            return;
        }
        set_calc_function<LibrePluck, &LibrePluck::next>();
    }
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibrePluck) {
    ft = inTable;
    registerUnit<LibrePluck>(inTable, "LibrePluck");
}
