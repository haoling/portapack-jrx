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

#include "jrx_bands.hpp"

#include "receiver_model.hpp"

namespace jrx {

namespace {

constexpr rf::Frequency MHz(double v) {
    return static_cast<rf::Frequency>(v * 1000000.0 + 0.5);
}

const DemodInfo demod_table[demod_count] = {
    // AM configuration index: 0 = DSB 9k, 1 = DSB 6k
    // NBFM configuration index: 0 = 8k5, 1 = 11k, 2 = 12k5, 3 = 16k
    // WFM configuration index: 0 = 200k
    {"AM", static_cast<uint8_t>(ReceiverModel::Mode::AMAudio), 0},
    {"AM-N", static_cast<uint8_t>(ReceiverModel::Mode::AMAudio), 1},
    {"FM-N", static_cast<uint8_t>(ReceiverModel::Mode::NarrowbandFMAudio), 0},
    {"FM", static_cast<uint8_t>(ReceiverModel::Mode::NarrowbandFMAudio), 3},
    {"WFM", static_cast<uint8_t>(ReceiverModel::Mode::WidebandFMAudio), 0},
    {"SAM", static_cast<uint8_t>(ReceiverModel::Mode::AMAudio), 12},
};

}  // namespace

const DemodInfo& demod_info(Demod d) {
    const auto i = static_cast<size_t>(d);
    return demod_table[i < demod_count ? i : 0];
}

// Band 0 is "free tuning" over the whole range. Narrower bands come later
// so band_for_frequency() picks the most specific one.
const Band bands[] = {
    {"フリー（全帯域）", MHz(1), MHz(6000), Demod::FMN, 12500},
    {"航空無線 VHF", MHz(118), MHz(136.975), Demod::SAM, 25000},
    {"航空無線 UHF", MHz(225), MHz(399.975), Demod::SAM, 25000},
    {"鉄道・業務 150MHz帯", MHz(142), MHz(170), Demod::FMN, 6250},
    {"鉄道・業務 400MHz帯", MHz(335.4), MHz(470), Demod::FMN, 6250},
    {"船舶無線 国際VHF", MHz(156.025), MHz(162.025), Demod::FM, 25000},
    {"特定小電力 単信", MHz(422.05), MHz(422.3), Demod::FMN, 12500},
    {"特定小電力 中継", MHz(440.025), MHz(440.25), Demod::FMN, 12500},
    {"アマチュア 144MHz", MHz(144), MHz(146), Demod::FM, 20000},
    {"アマチュア 430MHz", MHz(430), MHz(440), Demod::FM, 20000},
    {"市民ラジオ", MHz(26.968), MHz(27.144), Demod::SAM, 4000},
    {"FM放送", MHz(76), MHz(95), Demod::WFM, 100000},
};

const size_t band_count = sizeof(bands) / sizeof(bands[0]);

size_t band_for_frequency(rf::Frequency f) {
    size_t best = 0;
    rf::Frequency best_width = bands[0].hi - bands[0].lo;
    for (size_t i = 1; i < band_count; i++) {
        if (f >= bands[i].lo && f <= bands[i].hi) {
            const auto width = bands[i].hi - bands[i].lo;
            if (width < best_width) {
                best = i;
                best_width = width;
            }
        }
    }
    return best;
}

const uint32_t steps[] = {
    1000, 4000, 5000, 6250, 8330, 10000, 12500, 20000, 25000, 50000, 100000, 1000000};
const size_t step_count = sizeof(steps) / sizeof(steps[0]);

size_t step_index(uint32_t step) {
    for (size_t i = 0; i < step_count; i++)
        if (steps[i] == step)
            return i;
    return 6;  // 12.5k
}

void format_mhz(rf::Frequency f, char* out, size_t out_size, int decimals) {
    if (f < 0)
        f = 0;
    const uint64_t hz = static_cast<uint64_t>(f);
    const uint32_t mhz = hz / 1000000;
    uint32_t frac = hz % 1000000;
    for (int i = decimals; i < 6; i++)
        frac /= 10;

    char buf[24];
    size_t n = 0;
    // integer part
    char tmp[12];
    size_t t = 0;
    uint32_t v = mhz;
    do {
        tmp[t++] = '0' + (v % 10);
        v /= 10;
    } while (v && t < sizeof(tmp));
    while (t)
        buf[n++] = tmp[--t];
    if (decimals > 0) {
        buf[n++] = '.';
        for (int i = decimals - 1; i >= 0; i--) {
            uint32_t d = frac;
            for (int k = 0; k < i; k++)
                d /= 10;
            buf[n++] = '0' + (d % 10);
        }
    }
    buf[n] = 0;

    size_t i = 0;
    for (; i + 1 < out_size && buf[i]; i++)
        out[i] = buf[i];
    if (out_size)
        out[i] = 0;
}

}  // namespace jrx
