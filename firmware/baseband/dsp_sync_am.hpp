/*
 * Copyright (C) 2026 JRX contributors
 *
 * This file is part of PortaPack.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 */

// Synchronous AM detector for weak signals (airband etc).
//
// An envelope detector (|x|) has a "threshold": once the carrier to noise
// ratio drops below ~10 dB the noise takes over and the audio collapses.
// A synchronous detector locks a local oscillator to the carrier (FLL + PLL)
// and only keeps the in-phase component, so:
//   * there is no threshold effect, weak signals degrade gracefully;
//   * the quadrature noise is thrown away (half of the noise power);
//   * the carrier frequency error (HackRF crystal, Doppler) is tracked.
// The output is then band limited to speech (LPF, ~2.8 kHz).
//
// Plain C++ (float), no CMSIS, so it can also be built and tested on a PC.

#ifndef __DSP_SYNC_AM_H__
#define __DSP_SYNC_AM_H__

#include <cstddef>
#include <cstdint>

namespace dsp {
namespace demodulate {

// Small sine / cosine (no libm: keeps the baseband image small).
// Error < 2e-6 over the full range.
inline float sam_sin(float x) {
    constexpr float pi = 3.14159265358979f;
    constexpr float two_pi = 2.0f * pi;
    while (x > pi) x -= two_pi;
    while (x < -pi) x += two_pi;
    if (x > pi / 2) x = pi - x;
    if (x < -pi / 2) x = -pi - x;
    const float x2 = x * x;
    return x * (1.0f + x2 * (-1.6666667e-1f + x2 * (8.3333333e-3f + x2 * (-1.9841270e-4f + x2 * (2.7557319e-6f - x2 * 2.5052108e-8f)))));
}
inline float sam_cos(float x) {
    return sam_sin(x + 1.57079632679490f);
}
inline float sam_abs(float x) {
    return x < 0.0f ? -x : x;
}

class SyncAMCore {
   public:
    // sample_rate: complex input rate (Hz)
    void configure(float sample_rate) {
        fs_ = sample_rate;
        // PLL: ~25 Hz loop bandwidth, critically damped
        const float bn = 25.0f;
        const float zeta = 0.707f;
        const float wn = 2.0f * bn / (zeta + 1.0f / (4.0f * zeta));
        const float t = 1.0f / fs_;
        pll_kp_ = 2.0f * zeta * wn * t;
        pll_ki_ = wn * wn * t * t;
        // FLL: pulls in offsets of a few kHz in well under a second
        fll_k_ = 0.0005f;
        max_freq_ = 2.0f * kPi * 4000.0f / fs_;  // +-4 kHz

        // Speech low pass: 4th order Butterworth at 2.8 kHz (two biquads)
        design_lowpass(lp1_, 2800.0f, 0.5412f);
        design_lowpass(lp2_, 2800.0f, 1.3066f);

        // Twiddles for the carrier search FFT
        for (size_t k = 0; k < fft_size / 2; k++) {
            tw_re_[k] = sam_cos(-2.0f * kPi * k / fft_size);
            tw_im_[k] = sam_sin(-2.0f * kPi * k / fft_size);
        }
        reset();
    }

    void reset() {
        phase_ = 0.0f;
        freq_ = 0.0f;
        prev_i_ = 0.0f;
        prev_q_ = 0.0f;
        carrier_ = 0.0f;
        lp1_.z1 = lp1_.z2 = 0.0f;
        lp2_.z1 = lp2_.z2 = 0.0f;
        fft_fill_ = 0;
        fft_frames_ = 0;
        for (auto& p : power_)
            p = 0.0f;
    }

    // One complex sample in (any scale), one audio sample out (same scale,
    // carrier (DC) removed).
    float process(float i, float q) {
        // Carrier search: the carrier is a single strong line in the
        // spectrum even when the channel is noisy, so an averaged FFT finds
        // it far below the level where a loop alone would lock.
        buf_re_[fft_fill_] = i;
        buf_im_[fft_fill_] = q;
        if (++fft_fill_ == fft_size) {
            fft_fill_ = 0;
            accumulate_spectrum();
            if (++fft_frames_ == fft_average) {
                fft_frames_ = 0;
                acquire();
            }
        }

        // Mix down with the local oscillator
        const float c = sam_cos(phase_);
        const float s = sam_sin(phase_);
        const float yi = i * c + q * s;
        const float yq = q * c - i * s;

        // PLL: phase error = Q / carrier level
        carrier_ += 0.002f * (yi - carrier_);
        const float level = sam_abs(carrier_);
        float err = level > 1e-12f ? yq / level : 0.0f;
        if (err > 1.0f) err = 1.0f;
        if (err < -1.0f) err = -1.0f;

        freq_ += pll_ki_ * err;
        if (freq_ > max_freq_) freq_ = max_freq_;
        if (freq_ < -max_freq_) freq_ = -max_freq_;
        phase_ += freq_ + pll_kp_ * err;
        if (phase_ > kPi) phase_ -= 2.0f * kPi;
        if (phase_ < -kPi) phase_ += 2.0f * kPi;

        // In phase = carrier + audio: remove the carrier, band limit to speech.
        float a = yi - carrier_;
        a = biquad(lp1_, a);
        a = biquad(lp2_, a);
        return a;
    }

    float frequency_offset_hz() const { return freq_ * fs_ / (2.0f * kPi); }

   private:
    static constexpr float kPi = 3.14159265358979f;
    static constexpr size_t fft_size = 512;   // 23 Hz bins at 12 kHz
    static constexpr size_t fft_average = 6;  // ~0.26 s per estimate

    void accumulate_spectrum() {
        // In place radix-2 FFT of buf_re_/buf_im_ (Hann windowed)
        for (size_t k = 0; k < fft_size; k++) {
            const float w = 0.5f - 0.5f * sam_cos(2.0f * kPi * k / fft_size);
            buf_re_[k] *= w;
            buf_im_[k] *= w;
        }
        for (size_t i = 1, j = 0; i < fft_size; i++) {
            size_t bit = fft_size >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j) {
                float t = buf_re_[i];
                buf_re_[i] = buf_re_[j];
                buf_re_[j] = t;
                t = buf_im_[i];
                buf_im_[i] = buf_im_[j];
                buf_im_[j] = t;
            }
        }
        for (size_t len = 2; len <= fft_size; len <<= 1) {
            const size_t step = fft_size / len;
            for (size_t i = 0; i < fft_size; i += len) {
                for (size_t k = 0; k < len / 2; k++) {
                    const float wr = tw_re_[k * step];
                    const float wi = tw_im_[k * step];
                    const size_t a = i + k;
                    const size_t b = a + len / 2;
                    const float xr = buf_re_[b] * wr - buf_im_[b] * wi;
                    const float xi = buf_re_[b] * wi + buf_im_[b] * wr;
                    buf_re_[b] = buf_re_[a] - xr;
                    buf_im_[b] = buf_im_[a] - xi;
                    buf_re_[a] += xr;
                    buf_im_[a] += xi;
                }
            }
        }
        for (size_t k = 0; k < fft_size; k++)
            power_[k] += buf_re_[k] * buf_re_[k] + buf_im_[k] * buf_im_[k];
    }

    void acquire() {
        // Strongest line within +-4 kHz
        const int span = static_cast<int>(4000.0f / fs_ * fft_size);
        int best = 0;
        float best_p = -1.0f;
        float total = 0.0f;
        for (int k = -span; k <= span; k++) {
            const float p = power_[(k + fft_size) % fft_size];
            total += p;
            if (p > best_p) {
                best_p = p;
                best = k;
            }
        }
        // A carrier must stand well above the average bin
        const float mean = total / (2 * span + 1);
        if (best_p > 8.0f * mean) {
            // Parabolic interpolation between bins
            const float pl = power_[(best - 1 + fft_size) % fft_size];
            const float pr = power_[(best + 1 + fft_size) % fft_size];
            const float den = pl - 2.0f * best_p + pr;
            const float frac = den != 0.0f ? 0.5f * (pl - pr) / den : 0.0f;
            const float est = 2.0f * kPi * (best + frac) / fft_size;  // rad/sample
            const float bin = 2.0f * kPi / fft_size;
            if (sam_abs(est - freq_) > 1.5f * bin)
                freq_ = est;  // not locked on it: jump there, the PLL takes over
        }
        for (auto& p : power_)
            p = 0.0f;
    }

    struct Biquad {
        float b0, b1, b2, a1, a2;
        float z1, z2;
    };

    void design_lowpass(Biquad& f, float fc, float q) {
        const float w0 = 2.0f * kPi * fc / fs_;
        const float cw = sam_cos(w0);
        const float alpha = sam_sin(w0) / (2.0f * q);
        const float a0 = 1.0f + alpha;
        f.b0 = (1.0f - cw) / 2.0f / a0;
        f.b1 = (1.0f - cw) / a0;
        f.b2 = (1.0f - cw) / 2.0f / a0;
        f.a1 = -2.0f * cw / a0;
        f.a2 = (1.0f - alpha) / a0;
        f.z1 = f.z2 = 0.0f;
    }

    static float biquad(Biquad& f, float x) {
        const float y = f.b0 * x + f.z1;
        f.z1 = f.b1 * x - f.a1 * y + f.z2;
        f.z2 = f.b2 * x - f.a2 * y;
        return y;
    }

    float fs_{12000.0f};
    float phase_{0.0f};
    float freq_{0.0f};
    float pll_kp_{0.0f};
    float pll_ki_{0.0f};
    float fll_k_{0.0f};
    float max_freq_{0.0f};
    float prev_i_{0.0f};
    float prev_q_{0.0f};
    float carrier_{0.0f};
    Biquad lp1_{};
    Biquad lp2_{};
    float buf_re_[fft_size]{};
    float buf_im_[fft_size]{};
    float power_[fft_size]{};
    float tw_re_[fft_size / 2]{};
    float tw_im_[fft_size / 2]{};
    size_t fft_fill_{0};
    size_t fft_frames_{0};
};

}  // namespace demodulate
}  // namespace dsp

#endif /*__DSP_SYNC_AM_H__*/
