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

// Japanese (CJK) glyph lookup for the UI painter.
//
// Glyphs are 12x12 pixels, 18 bytes, packed row major LSB first.
// The characters used by the JRX UI are built into the firmware; any other
// character (memory names typed by the user etc.) is read from the SD card
// file FONTS/JFONT12.BIN, which is indexed directly by Unicode code point.

#ifndef __JRX_JFONT_H__
#define __JRX_JFONT_H__

#include <cstddef>
#include <cstdint>

namespace jrx {
namespace jfont {

constexpr int glyph_width = 12;
constexpr int glyph_height = 12;
constexpr size_t glyph_bytes = (glyph_width * glyph_height + 7) / 8;

struct BuiltinGlyph {
    uint16_t codepoint;
    uint8_t bits[glyph_bytes];
};

extern const BuiltinGlyph builtin_glyphs[];
extern const size_t builtin_glyph_count;

// Returns the 18 byte glyph for a code point, or nullptr if there is none.
const uint8_t* find_glyph(uint32_t codepoint);

}  // namespace jfont
}  // namespace jrx

#endif /*__JRX_JFONT_H__*/
