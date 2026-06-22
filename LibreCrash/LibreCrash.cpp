#include "feedback.hpp"
#include "filters.hpp"
#include "noise.hpp"
#include "phase_distortion.hpp"
#include <SC_PlugIn.hpp>
#include <SC_RGen.h>
#include <algorithm>

namespace {

auto sanitize_attenuation(float value) -> float {
    return std::clamp(value, -1.F, 1.F);
}

class LibreCrash : public SCUnit {
    const float feedback_attenuation_;
    Feedback feedback_;
    DelayAllpass ap_;
    PhaseDistortion pd_;
    Perlin perlin_;

  public:
    LibreCrash()
        : feedback_attenuation_(sanitize_attenuation(in0(1))),
          feedback_(mWorld, seconds_to_samples(
                                in0(2), static_cast<float>(sampleRate()))),
          ap_(mWorld, in0(3), in0(4), in0(5), static_cast<float>(sampleRate())),
          pd_(in0(6), in0(7), static_cast<float>(sampleRate())),
          perlin_(mParent->mRGen->trand()) {
        if (!feedback_.valid() || !ap_.valid()) {
            mCalcFunc = ft->fClearUnitOutputs;
            ClearUnitOutputs(this, 1);
            mDone = 1;
            return;
        }
        mCalcFunc = make_calc_function<LibreCrash, &LibreCrash::next>();
        next(1);
    }

    void next(int n_samples) {
        const auto *const excitation_buf = in(0);
        auto *const out_buf = out(0);
        for (int i = 0; i < n_samples; ++i) {
            const auto x =
                feedback_attenuation_ *
                pd_.next(ap_.next(feedback_.read(perlin_.next() * 2.F)));
            feedback_.write(excitation_buf[i] + x);
            out_buf[i] = x;
        }
    }
};

} // namespace

// NOLINTNEXTLINE
PluginLoad(LibreCrash) {
    ft = inTable;
    registerUnit<LibreCrash>(inTable, "LibreCrash");
}
