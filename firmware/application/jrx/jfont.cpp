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

#include "jfont.hpp"

#include "file.hpp"
#include "sd_card.hpp"

#include <cstring>

namespace jrx {
namespace jfont {

namespace {

// Small cache for glyphs read from the SD card, including misses, so a
// screen redraw does not hit the card for every character.
struct CacheEntry {
    uint16_t codepoint;
    bool present;
    uint8_t bits[glyph_bytes];
};

constexpr size_t cache_size = 24;
CacheEntry cache[cache_size]{};
size_t cache_used = 0;
size_t cache_next = 0;

const uint8_t* find_builtin(uint32_t codepoint) {
    size_t lo = 0;
    size_t hi = builtin_glyph_count;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        const auto cp = builtin_glyphs[mid].codepoint;
        if (cp == codepoint)
            return builtin_glyphs[mid].bits;
        if (cp < codepoint)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}

bool read_from_sd(uint32_t codepoint, uint8_t* out) {
    if (sd_card::status() != sd_card::Status::Mounted)
        return false;

    static File file{};
    if (file.open(u"/FONTS/JFONT12.BIN").is_valid())
        return false;  // open() returns an error when it fails

    bool ok = false;
    if (!file.seek(codepoint * glyph_bytes).is_error()) {
        const auto result = file.read(out, glyph_bytes);
        ok = result.is_ok() && *result == glyph_bytes;
    }
    file.close();

    if (!ok)
        return false;
    for (size_t i = 0; i < glyph_bytes; i++)
        if (out[i])
            return true;
    return false;  // all zero: no glyph in the font
}

}  // namespace

const uint8_t* find_glyph(uint32_t codepoint) {
    if (codepoint > 0xFFFF)
        return nullptr;

    if (const auto builtin = find_builtin(codepoint))
        return builtin;

    for (size_t i = 0; i < cache_used; i++) {
        if (cache[i].codepoint == codepoint)
            return cache[i].present ? cache[i].bits : nullptr;
    }

    auto& entry = cache[cache_next];
    cache_next = (cache_next + 1) % cache_size;
    if (cache_used < cache_size)
        cache_used++;

    entry.codepoint = codepoint;
    entry.present = read_from_sd(codepoint, entry.bits);
    return entry.present ? entry.bits : nullptr;
}

}  // namespace jfont
}  // namespace jrx

namespace ui {
// Hook used by ui::Painter (common/ui_painter.cpp).
const uint8_t* ui_wide_glyph_lookup(uint32_t codepoint) {
    return jrx::jfont::find_glyph(codepoint);
}
}  // namespace ui
