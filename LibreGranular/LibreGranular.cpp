#include "rt_ptr.hpp"
#include <SC_PlugIn.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace {

template <typename T> inline auto next_pow2(T n) -> T {
    return static_cast<T>(
        std::bit_ceil(static_cast<unsigned>(std::max(n, static_cast<T>(1)))));
}

inline auto ring_size_from_seconds(float seconds, float sr) -> size_t {
    return next_pow2(static_cast<size_t>(std::ceil(
        std::clamp(static_cast<double>(seconds) * static_cast<double>(sr), 4.0,
                   static_cast<double>(1U << 20)))));
}

inline auto max_grains_from_param(float v) -> size_t {
    return std::clamp(static_cast<size_t>(v), 1UL, 128UL);
}

inline auto wrap_pos(float x, float mod, float inv_mod) -> float {
    return x - (std::floor(x * inv_mod) * mod);
}

constexpr size_t k_hann_size = 1024;

struct Grain {
    float read_pos = 0.F;
    float speed = 1.F;
    float remaining = 0.F;
    float inv_duration = 1.F;
};

class LibreGranular : public SCUnit {
    size_t m_ring_size;
    size_t m_ring_mask;
    size_t m_max_grains;
    RTPtr<float> m_ring;
    RTPtr<Grain> m_grains;
    RTPtr<uint32_t> m_active;
    RTPtr<float> m_hann;
    size_t m_active_count = 0;
    size_t m_write_pos = 0;
    float m_write_gain = 0.F;
    float m_prev_trig = 0.F;
    float m_fade_coeff;
    float m_sr;
    float m_ring_d;
    float m_inv_ring_d;

    void next(int n_samples) {
        auto *ring = m_ring.get();
        auto *grains = m_grains.get();
        auto *active = m_active.get();
        auto *hann = m_hann.get();
        const auto ring_d = m_ring_d;
        const auto inv_ring_d = m_inv_ring_d;
        const auto sr = m_sr;

        const auto *in_sig = in(0);
        const auto *in_gate = in(1);
        const auto *in_trig = in(2);
        const auto *in_off = in(3);
        const auto *in_dur = in(4);
        const auto *in_speed = in(5);
        const ptrdiff_t sig_stride = isAudioRateIn(0) ? 1 : 0;
        const ptrdiff_t gate_stride = isAudioRateIn(1) ? 1 : 0;
        const ptrdiff_t trig_stride = isAudioRateIn(2) ? 1 : 0;
        const ptrdiff_t off_stride = isAudioRateIn(3) ? 1 : 0;
        const ptrdiff_t dur_stride = isAudioRateIn(4) ? 1 : 0;
        const ptrdiff_t speed_stride = isAudioRateIn(5) ? 1 : 0;
        auto *out_buf = out(0);

        for (int i = 0; i < n_samples; ++i) {
            const auto sig = in_sig[i * sig_stride];
            const auto gate = in_gate[i * gate_stride];
            const auto trig = in_trig[i * trig_stride];
            const auto off = in_off[i * off_stride];
            const auto dur = in_dur[i * dur_stride];
            const auto speed = in_speed[i * speed_stride];

            if (gate > 0.F) {
                m_write_gain += (1.F - m_write_gain) * m_fade_coeff;
                ring[m_write_pos] = sig * m_write_gain;
                m_write_pos = (m_write_pos + 1) & m_ring_mask;
            } else {
                m_write_gain = 0.F;
            }

            if (m_prev_trig <= 0.F && trig > 0.F) {
                Grain *slot = nullptr;
                size_t slot_idx = 0;
                for (size_t j = 0; j < m_max_grains; j++) {
                    if (grains[j].remaining == 0.F) {
                        slot = &grains[j];
                        slot_idx = j;
                        break;
                    }
                }
                if (slot != nullptr) {
                    auto dur_samples = std::max(1.F, std::round(dur * sr));

                    if (speed >= 0.F) {
                        const auto off_s =
                            std::clamp(off * sr, 1.F, ring_d - 2.F);
                        slot->read_pos =
                            wrap_pos(static_cast<float>(m_write_pos) - off_s,
                                     ring_d, inv_ring_d);
                        if (speed > 1.F)
                            dur_samples = std::clamp(off_s / (speed - 1.F), 1.F,
                                                     dur_samples);
                    } else {
                        const auto off_s =
                            std::clamp(off * sr, 0.F, ring_d - 2.F);
                        slot->read_pos = wrap_pos(
                            static_cast<float>(m_write_pos) - 1.F - off_s,
                            ring_d, inv_ring_d);
                        const auto max_rev =
                            1.F + ((ring_d - 2.F - off_s) /
                                   std::max(1e-3F, std::abs(speed)));
                        dur_samples = std::clamp(max_rev, 1.F, dur_samples);
                    }

                    slot->speed = speed;
                    slot->remaining = dur_samples;
                    slot->inv_duration = 1.F / std::max(1.F, dur_samples);
                    active[m_active_count++] = static_cast<uint32_t>(slot_idx);
                }
            }
            m_prev_trig = trig;

            float mix = 0.F;
            size_t a = 0;
            while (a < m_active_count) {
                auto &g = grains[active[a]];
                const auto fp = std::floor(g.read_pos);
                const auto i0 = static_cast<int>(fp) & m_ring_mask;
                const auto frac = g.read_pos - fp;
                const auto s0 = ring[i0];
                const auto samp =
                    s0 + (frac * (ring[(i0 + 1) & m_ring_mask] - s0));
                const auto progress =
                    1.F - ((g.remaining - 0.5F) * g.inv_duration);
                const auto table_pos = std::clamp(progress, 0.F, 1.F) *
                                       static_cast<float>(k_hann_size);
                const auto table_idx =
                    std::min(static_cast<size_t>(table_pos), k_hann_size - 1);
                mix += hann[table_idx] * samp;
                g.read_pos = wrap_pos(g.read_pos + g.speed, ring_d, inv_ring_d);
                g.remaining -= 1.F;
                if (g.remaining <= 0.F) {
                    g.remaining = 0.F;
                    active[a] = active[--m_active_count];
                } else {
                    ++a;
                }
            }
            out_buf[i] = mix;
        }
    }

  public:
    LibreGranular()
        : m_ring_size(
              ring_size_from_seconds(in0(7), static_cast<float>(sampleRate()))),
          m_ring_mask(m_ring_size - 1),
          m_max_grains(max_grains_from_param(in0(6))),
          m_ring(rt_alloc<float>(mWorld, m_ring_size)),
          m_grains(rt_alloc<Grain>(mWorld, m_max_grains)),
          m_active(rt_alloc<uint32_t>(mWorld, m_max_grains)),
          m_hann(rt_alloc<float>(mWorld, k_hann_size)),
          m_fade_coeff(1.F - std::expf(-1.F / (0.01F * static_cast<float>(
                                                           sampleRate())))),
          m_sr(static_cast<float>(sampleRate())),
          m_ring_d(static_cast<float>(m_ring_size)),
          m_inv_ring_d(1.F / static_cast<float>(m_ring_size)) {
        if (!m_ring || !m_grains || !m_active || !m_hann) {
            mCalcFunc = ft->fClearUnitOutputs;
            ClearUnitOutputs(this, 1);
            mDone = 1;
            return;
        }
        for (size_t i = 0; i < k_hann_size; ++i)
            m_hann.get()[i] =
                0.5F * (1.F - std::cos(2.F * std::numbers::pi_v<float> *
                                       ((static_cast<float>(i) + 0.5F) /
                                        static_cast<float>(k_hann_size))));
        set_calc_function<LibreGranular, &LibreGranular::next>();
    }
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibreGranular) {
    ft = inTable;
    registerUnit<LibreGranular>(inTable, "LibreGranular");
}
