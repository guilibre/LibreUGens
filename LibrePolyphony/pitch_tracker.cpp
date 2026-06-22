#include "pitch_tracker.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>

namespace libre_polyphony {

namespace {

constexpr size_t k_max_lag_cap = 5000;

template <typename T> inline auto next_pow2(T n) -> T {
    return static_cast<T>(
        std::bit_ceil(static_cast<unsigned>(std::max(n, static_cast<T>(1)))));
}

void fft_forward(float *__restrict re, float *__restrict im,
                 float const *__restrict tr, float const *__restrict ti,
                 uint16_t const *swaps, size_t n_swaps, size_t n) {
    for (size_t p = 0; p < n_swaps; ++p) {
        auto const a = swaps[2 * p];
        auto const b = swaps[(2 * p) + 1];
        std::swap(re[a], re[b]);
        std::swap(im[a], im[b]);
    }
    for (size_t i = 0; i < n; i += 4) {
        const auto r0 = re[i] + re[i + 1];
        const auto r1 = re[i] - re[i + 1];
        const auto r2 = re[i + 2] + re[i + 3];
        const auto r3 = re[i + 2] - re[i + 3];
        const auto i0 = im[i] + im[i + 1];
        const auto i1 = im[i] - im[i + 1];
        const auto i2 = im[i + 2] + im[i + 3];
        const auto i3 = im[i + 2] - im[i + 3];
        re[i] = r0 + r2;
        im[i] = i0 + i2;
        re[i + 1] = r1 + i3;
        im[i + 1] = i1 - r3;
        re[i + 2] = r0 - r2;
        im[i + 2] = i0 - i2;
        re[i + 3] = r1 - i3;
        im[i + 3] = i1 + r3;
    }
    for (size_t half = 4; half < n; half <<= 1)
        for (size_t i = 0; i < n; i += 2 * half) {
            float *__restrict ar = re + i;
            float *__restrict ai = im + i;
            float *__restrict br = ar + half;
            float *__restrict bi = ai + half;
            float const *__restrict wr = tr + half;
            float const *__restrict wi = ti + half;
            for (size_t j = 0; j < half; ++j) {
                const auto vr = (br[j] * wr[j]) - (bi[j] * wi[j]);
                const auto vi = (br[j] * wi[j]) + (bi[j] * wr[j]);
                br[j] = ar[j] - vr;
                bi[j] = ai[j] - vi;
                ar[j] += vr;
                ai[j] += vi;
            }
        }
}

} // namespace

PitchTracker::PitchTracker(World *world, float min_freq, float max_freq,
                           float amp_thresh)
    : sample_rate_(world->mSampleRate > 0.F
                       ? static_cast<float>(world->mSampleRate)
                       : 44100.F),
      min_freq_(20.F), max_freq_(20.F), window_samples_(8), hop_samples_(32),
      min_lag_(1), max_lag_(2), ring_size_(16),
      env_coeff_(1.F - std::expf(-1.F / (0.01F * sample_rate_))),
      amp_thresh_(std::max(0.F, amp_thresh)) {
    auto lo = std::clamp(min_freq, 20.F, 0.45F * sample_rate_);
    auto hi = std::clamp(max_freq, 20.F, 0.45F * sample_rate_);
    if (lo > hi) std::swap(lo, hi);
    min_freq_ = lo;
    max_freq_ = hi;

    window_samples_ = std::max<size_t>(
        8, static_cast<size_t>(std::ceil(2.F * sample_rate_ / min_freq_)));
    hop_samples_ = std::max<size_t>(32, window_samples_ / 4);
    min_lag_ = std::max<size_t>(
        1, static_cast<size_t>(std::floor(sample_rate_ / max_freq_)));
    const auto capped_lag = std::min<size_t>(
        k_max_lag_cap - 1,
        static_cast<size_t>(std::ceil(sample_rate_ / min_freq_)));
    max_lag_ = std::max(capped_lag, min_lag_ + 2);
    max_lag_ = std::min(max_lag_, window_samples_ - 1);
    ring_size_ = next_pow2(2UL * window_samples_);

    fft_size_ = next_pow2(window_samples_ + max_lag_ + 1);

    ring_ = rt_alloc<float>(world, ring_size_);
    frame_ = rt_alloc<float>(world, window_samples_);
    diff_ = rt_alloc<float>(world, max_lag_ + 2);
    prefix_e_ = rt_alloc<float>(world, window_samples_ + 1);
    fft_re_ = rt_alloc<float>(world, fft_size_ / 2);
    fft_im_ = rt_alloc<float>(world, fft_size_ / 2);
    tw_re_ = rt_alloc<float>(world, fft_size_);
    tw_im_ = rt_alloc<float>(world, fft_size_);
    if (tw_re_ && tw_im_)
        for (size_t h = 1; h < fft_size_; h <<= 1)
            for (size_t j = 0; j < h; ++j) {
                const auto a = -std::numbers::pi * static_cast<double>(j) /
                               static_cast<double>(h);
                tw_re_.get()[h + j] = static_cast<float>(std::cos(a));
                tw_im_.get()[h + j] = static_cast<float>(std::sin(a));
            }
    swaps_ = rt_alloc<uint16_t>(world, fft_size_ / 2);
    if (swaps_)
        for (size_t i = 1, j = 0; i < fft_size_ / 2; ++i) {
            auto bit = fft_size_ >> 2;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                swaps_.get()[2 * n_swaps_] = static_cast<uint16_t>(i);
                swaps_.get()[(2 * n_swaps_) + 1] = static_cast<uint16_t>(j);
                ++n_swaps_;
            }
        }
    ring_mask_ = ring_size_ - 1;
}

auto PitchTracker::valid() -> bool {
    return static_cast<bool>(ring_) && static_cast<bool>(frame_) &&
           static_cast<bool>(diff_) && static_cast<bool>(prefix_e_) &&
           static_cast<bool>(fft_re_) && static_cast<bool>(fft_im_) &&
           static_cast<bool>(tw_re_) && static_cast<bool>(tw_im_) &&
           static_cast<bool>(swaps_);
}

void PitchTracker::copy_frame() {
    auto const start = (write_pos_ + ring_size_ - window_samples_) & ring_mask_;
    auto const first = std::min(window_samples_, ring_size_ - start);
    std::memcpy(frame_.get(), ring_.get() + start, first * sizeof(float));
    std::memcpy(frame_.get() + first, ring_.get(),
                (window_samples_ - first) * sizeof(float));
}

auto PitchTracker::push_sample(float x, YinResult &out) -> bool {
    ring_.get()[write_pos_] = x;
    write_pos_ = (write_pos_ + 1) & ring_mask_;
    env_sq_ += ((x * x) - env_sq_) * env_coeff_;
    if (samples_buffered_ < window_samples_) ++samples_buffered_;
    if (++hop_counter_ < hop_samples_) return false;
    hop_counter_ = 0;
    out = (samples_buffered_ < window_samples_) ? YinResult{} : analyze();
    return true;
}

auto PitchTracker::hop_dur_seconds() const -> float {
    return static_cast<float>(hop_samples_) / sample_rate_;
}

void PitchTracker::set_amp_thresh(float amp_thresh) {
    amp_thresh_ = std::max(0.F, amp_thresh);
}

void PitchTracker::set_max_freq(float max_freq) {
    max_freq_ = std::clamp(max_freq, min_freq_, 0.45F * sample_rate_);
    min_lag_ = std::max<size_t>(
        1, static_cast<size_t>(std::floor(sample_rate_ / max_freq_)));
}

auto PitchTracker::level() const -> float {
    return std::sqrt(std::max(0.F, env_sq_));
}

auto PitchTracker::amp_thresh() const -> float { return amp_thresh_; }

auto PitchTracker::analyze() -> YinResult {
    if (level() < amp_thresh_) return {};

    copy_frame();
    float const *const x = frame_.get();
    float *const d = diff_.get();
    float *const prefix = prefix_e_.get();
    float *const re = fft_re_.get();
    float *const im = fft_im_.get();
    const auto w = window_samples_;
    const auto n = fft_size_;

    prefix[0] = 0.F;
    for (size_t i = 0; i < w; ++i) {
        prefix[i + 1] = prefix[i] + (x[i] * x[i]);
    }

    const auto m = n / 2;
    float const *const tr = tw_re_.get();
    float const *const ti = tw_im_.get();
    std::fill(re, re + m, 0.F);
    std::fill(im, im + m, 0.F);
    for (size_t i = 0; i < w; ++i) ((i & 1) != 0 ? im : re)[i / 2] = x[i];
    fft_forward(re, im, tr, ti, swaps_.get(), n_swaps_, m);
    auto const power = [&](size_t k, size_t r) -> float {
        const auto er = 0.5F * (re[k] + re[r]);
        const auto ei = 0.5F * (im[k] - im[r]);
        const auto odr = 0.5F * (im[k] + im[r]);
        const auto odi = -0.5F * (re[k] - re[r]);
        const auto c = tr[m + k];
        const auto s = ti[m + k];
        const auto a = er + (odr * c) - (odi * s);
        const auto b = ei + (odr * s) + (odi * c);
        return (a * a) + (b * b);
    };
    const auto dc = (re[0] + im[0]) * (re[0] + im[0]);
    const auto ny = (re[0] - im[0]) * (re[0] - im[0]);
    for (size_t k = 1; k <= m / 2; ++k) {
        const auto r = m - k;
        const auto pk = power(k, r);
        const auto pr = power(r, k);
        const auto e = 0.5F * (pk + pr);
        const auto dd = 0.5F * (pk - pr);
        const auto c = tr[m + k];
        const auto s = -ti[m + k];
        re[k] = e - (s * dd);
        im[k] = c * dd;
        re[r] = e + (s * dd);
        im[r] = c * dd;
    }
    re[0] = 0.5F * (dc + ny);
    im[0] = 0.5F * (dc - ny);
    fft_forward(im, re, tr, ti, swaps_.get(), n_swaps_, m);
    const auto inv_m = 1.F / static_cast<float>(m);

    auto const first_tau = std::max<size_t>(2, min_lag_);
    const auto max_tau = max_lag_;
    d[0] = 1.F;
    float running_sum = 0.F;
    int tau_est = -1;
    for (size_t tau = 1; tau <= max_tau; ++tau) {
        const auto sum = prefix[w - tau] + prefix[w] - prefix[tau] -
                         (2.F * inv_m * ((tau & 1) != 0 ? im : re)[tau / 2]);
        const auto sum_nonneg = std::max(0.F, sum);
        running_sum += sum_nonneg;
        d[tau] =
            sum_nonneg * static_cast<float>(tau) / std::max(running_sum, 1e-9F);

        const auto prev = tau - 1;
        if (prev >= first_tau && prev < max_tau && d[prev] < yin_threshold_ &&
            d[prev] < d[tau]) {
            tau_est = static_cast<int>(prev);
            break;
        }
    }

    if (tau_est < 0) return {};

    const auto s0 = d[tau_est - 1];
    const auto s1 = d[tau_est];
    const auto s2 = d[tau_est + 1];
    const auto denom = 2.F * ((2.F * s1) - s2 - s0);
    const auto shift = std::abs(denom) > 1e-9F ? (s2 - s0) / denom : 0.F;
    const auto tau_refined = std::max(1.F, static_cast<float>(tau_est) + shift);
    const auto freq =
        std::clamp(sample_rate_ / tau_refined, min_freq_, max_freq_);
    return {
        .voiced = true,
        .freq = freq,
        .confidence = std::clamp(1.F - s1, 0.F, 1.F),
    };
}

} // namespace libre_polyphony
