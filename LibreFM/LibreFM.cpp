#include "fm_solver.hpp"
#include "rt_ptr.hpp"
#include <SC_PlugIn.hpp>

namespace {

class LibreFM : public SCUnit {
    double phase{0.0};
    double prev_y{0.0};
    double two_pi_over_sr_;
    libre_fm::FeedbackSolver solver_;

    void next_sample(double freq, double m, float *buf, int i) {
        constexpr auto two_pi = 2.0 * std::numbers::pi;
        const auto inc = freq * two_pi_over_sr_;
        const auto y = solver_.solve(phase, m, prev_y);
        prev_y = y;
        buf[i] = static_cast<float>(y);
        phase += inc;
        if (phase >= two_pi || phase < 0.0)
            phase -= two_pi * std::floor(phase / two_pi);
    }

    void next_aa(int n_samples) {
        const auto *freq_buf = in(0);
        const auto *m_buf = in(1);
        auto *buf = mOutBuf[0];
        for (int i = 0; i < n_samples; ++i)
            next_sample(freq_buf[i], m_buf[i], buf, i);
    }

    void next_ak(int n_samples) {
        const auto *freq_buf = in(0);
        const double m = in0(1);
        auto *buf = mOutBuf[0];
        for (int i = 0; i < n_samples; ++i) next_sample(freq_buf[i], m, buf, i);
    }

    void next_ka(int n_samples) {
        const double freq = in0(0);
        const auto *m_buf = in(1);
        auto *buf = mOutBuf[0];
        for (int i = 0; i < n_samples; ++i) next_sample(freq, m_buf[i], buf, i);
    }

    void next_kk(int n_samples) {
        const double freq = in0(0);
        const double m = in0(1);
        auto *buf = mOutBuf[0];
        for (int i = 0; i < n_samples; ++i) next_sample(freq, m, buf, i);
    }

  public:
    LibreFM() : two_pi_over_sr_((2.0 * std::numbers::pi) / sampleRate()) {
        if (isAudioRateIn(0)) {
            if (isAudioRateIn(1))
                mCalcFunc = make_calc_function<LibreFM, &LibreFM::next_aa>();
            else
                mCalcFunc = make_calc_function<LibreFM, &LibreFM::next_ak>();
        } else {
            if (isAudioRateIn(1))
                mCalcFunc = make_calc_function<LibreFM, &LibreFM::next_ka>();
            else
                mCalcFunc = make_calc_function<LibreFM, &LibreFM::next_kk>();
        }
        mCalcFunc(this, 1);
    }

    LibreFM(const LibreFM &) = default;
    LibreFM(LibreFM &&) = delete;

    auto operator=(const LibreFM &) -> LibreFM & = default;
    auto operator=(LibreFM &&) -> LibreFM & = delete;

    ~LibreFM() = default;
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibreFM) {
    ft = inTable;
    registerUnit<LibreFM>(inTable, "LibreFM");
}
