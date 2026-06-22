#include "filters.hpp"
#include <SC_PlugIn.hpp>
#include <cstddef>

namespace {

class LibreRingMod : public SCUnit {
    static constexpr float k_input_scale = 0.1F;

    BiQuad carrier_lpf_;
    BiQuad mod_lpf_;
    BiQuad carrier_hpf_;
    BiQuad mod_hpf_;
    BiQuad output_hpf_;

    static constexpr auto k_d0 = 1.02F;
    static constexpr auto k_d1 = 0.98F;
    static constexpr auto k_d2 = 0.97F;
    static constexpr auto k_d3 = 1.03F;
    static constexpr auto k_inv_d0 = 1.F / k_d0;
    static constexpr auto k_inv_d1 = 1.F / k_d1;
    static constexpr auto k_inv_d2 = 1.F / k_d2;
    static constexpr auto k_inv_d3 = 1.F / k_d3;
    static constexpr auto k_is0 = 1.08F;
    static constexpr auto k_is1 = 0.94F;
    static constexpr auto k_is2 = 1.01F;
    static constexpr auto k_is3 = 0.97F;
    static constexpr auto k_rbulk = 0.15F;

    static auto diode(float v, float inv_vt_m, float is) -> float {
        const auto i_ideal = is * std::expm1(std::min(v * inv_vt_m, 20.F));
        return i_ideal / (1.F + (k_rbulk * std::abs(i_ideal)));
    }

    static auto bridge(float vc, float vm, float inv_vt) -> float {
        return diode(vc + vm, inv_vt * k_inv_d0, k_is0) -
               diode(vc - vm, inv_vt * k_inv_d1, k_is1) -
               diode(-vc + vm, inv_vt * k_inv_d2, k_is2) +
               diode(-vc - vm, inv_vt * k_inv_d3, k_is3);
    }

    static auto norm(float inv_vt) -> float {
        const auto peak = bridge(k_input_scale, k_input_scale, inv_vt);
        return (peak > 1e-9F) ? (1.F / peak) : 1.F;
    }

    float cached_vt_ = -1.F;
    float cached_norm_ = 1.F;

    auto norm_for(float vt, float inv_vt) -> float {
        if (vt != cached_vt_) {
            cached_vt_ = vt;
            cached_norm_ = norm(inv_vt);
        }
        return cached_norm_;
    }

    auto tick(float vc, float vm, float vt_norm, float leak, float inv_vt)
        -> float {
        const auto vc_a = carrier_lpf_.next(carrier_hpf_.next(vc));
        const auto vm_a = mod_lpf_.next(mod_hpf_.next(vm));

        const auto vc_s = vc_a * k_input_scale;
        const auto vm_s = vm_a * k_input_scale;
        const auto raw = (bridge(vc_s, vm_s, inv_vt) * vt_norm) + (vc_a * leak);

        return output_hpf_.next(raw);
    }

    void process(int n_samples, bool audio_carrier, bool audio_mod) {
        const auto *carrier = in(0);
        const auto *mod = in(1);
        const auto *bias = in(2);
        const auto *leak_buf = in(3);
        const auto carrier_stride = audio_carrier ? 1 : 0;
        const auto mod_stride = audio_mod ? 1 : 0;
        const auto bias_stride = isAudioRateIn(2) ? 1 : 0;
        const auto leak_stride = isAudioRateIn(3) ? 1 : 0;
        auto *output = out(0);

        for (int i = 0; i < n_samples; ++i) {
            const auto vt =
                std::max(bias[static_cast<ptrdiff_t>(i * bias_stride)], 1e-4F);
            const auto leak = leak_buf[static_cast<ptrdiff_t>(i * leak_stride)];
            const auto inv_vt = 1.F / vt;
            const auto vt_norm = norm_for(vt, inv_vt);
            output[i] =
                tick(carrier[static_cast<ptrdiff_t>(i * carrier_stride)],
                     mod[static_cast<ptrdiff_t>(i * mod_stride)], vt_norm, leak,
                     inv_vt);
        }
    }

    void next_aa(int n_samples) { process(n_samples, true, true); }
    void next_ak(int n_samples) { process(n_samples, true, false); }
    void next_ka(int n_samples) { process(n_samples, false, true); }
    void next_kk(int n_samples) { process(n_samples, false, false); }

  public:
    LibreRingMod()
        : carrier_lpf_(BiQuad::make_lowpass(in0(4), 0.707,
                                            static_cast<float>(sampleRate()))),
          mod_lpf_(BiQuad::make_lowpass(in0(4), 0.707,
                                        static_cast<float>(sampleRate()))),
          carrier_hpf_(BiQuad::make_highpass(in0(5), 0.707,
                                             static_cast<float>(sampleRate()))),
          mod_hpf_(BiQuad::make_highpass(in0(5), 0.707,
                                         static_cast<float>(sampleRate()))),
          output_hpf_(BiQuad::make_highpass(in0(5), 0.707,
                                            static_cast<float>(sampleRate()))) {
        if (isAudioRateIn(0)) {
            if (isAudioRateIn(1))
                mCalcFunc =
                    make_calc_function<LibreRingMod, &LibreRingMod::next_aa>();
            else
                mCalcFunc =
                    make_calc_function<LibreRingMod, &LibreRingMod::next_ak>();
        } else {
            if (isAudioRateIn(1))
                mCalcFunc =
                    make_calc_function<LibreRingMod, &LibreRingMod::next_ka>();
            else
                mCalcFunc =
                    make_calc_function<LibreRingMod, &LibreRingMod::next_kk>();
        }
        mCalcFunc(this, 1);
    }
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibreRingMod) {
    ft = inTable;
    registerUnit<LibreRingMod>(inTable, "LibreRingMod");
}
