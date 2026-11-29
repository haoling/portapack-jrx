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

// Japanese band plan presets and receive mode tables.

#ifndef __JRX_BANDS_H__
#define __JRX_BANDS_H__

#include "rf_path.hpp"

#include <cstddef>
#include <cstdint>

namespace jrx {

// Receive modes offered to the user (demodulator + filter).
enum class Demod : uint8_t {
    AM = 0,   // AM 9 kHz  (aviation, CB)
    AMN = 1,  // AM 6 kHz
    FMN = 2,  // FM 8.5 kHz (12.5 / 6.25 kHz channels: 特小, 業務, 鉄道)
    FM = 3,   // FM 16 kHz  (25 kHz channels: marine, amateur)
    WFM = 4,  // broadcast FM
    SAM = 5,  // synchronous AM 9 kHz (weak airband signals)
};
constexpr size_t demod_count = 6;

struct DemodInfo {
    const char* name;
    uint8_t receiver_mode;  // ReceiverModel::Mode
    uint8_t config_index;   // am/nbfm/wfm configuration index
};

const DemodInfo& demod_info(Demod d);

struct Band {
    const char* name;
    rf::Frequency lo;
    rf::Frequency hi;
    Demod demod;
    uint32_t step;
};

extern const Band bands[];
extern const size_t band_count;

// Index of the band that contains f (the most specific one), or 0 (free).
size_t band_for_frequency(rf::Frequency f);

// Frequency steps offered to the user.
extern const uint32_t steps[];
extern const size_t step_count;
size_t step_index(uint32_t step);

// "118.1000" style text with the given number of decimals (MHz).
void format_mhz(rf::Frequency f, char* out, size_t out_size, int decimals);

}  // namespace jrx

#endif /*__JRX_BANDS_H__*/
