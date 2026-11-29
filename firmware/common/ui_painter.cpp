/*
 * Copyright (C) 2014 Jared Boone, ShareBrained Technology, Inc.
 * Copyright (C) 2024 zxkmm
 *
 * This file is part of PortaPack.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

#include "ui_painter.hpp"

#include "ui_widget.hpp"

#include "portapack.hpp"

#include <algorithm>
using namespace portapack;

namespace ui {

Style Style::invert() const {
    return {
        .font = font,
        .background = foreground,
        .foreground = background};
}

int Painter::draw_char(Point p, const Style& style, char c, uint8_t zoom_level) {
    const auto glyph = style.font.glyph(c);

    display.draw_glyph(p, glyph, style.foreground, style.background, zoom_level);

    return glyph.advance().x() * zoom_level;
}

// Glyph lookup for characters outside Latin-1, provided by the JRX Japanese
// font module (application/jrx/jfont.cpp). Returns nullptr if missing.
const uint8_t* ui_wide_glyph_lookup(uint32_t codepoint);

namespace {

constexpr int wide_glyph_size = 12;  // 12x12 glyphs

// Decodes a valid UTF-8 multi byte sequence starting at text[i].
// Returns its length (2..4), or 1 if text[i] is not the start of one
// (plain ASCII, or a raw Latin-1 byte as used by the original firmware).
size_t utf8_decode(std::string_view text, size_t i, uint32_t& codepoint) {
    const uint8_t lead = text[i];
    size_t len;
    if ((lead & 0xE0) == 0xC0) {
        len = 2;
        codepoint = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        len = 3;
        codepoint = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        len = 4;
        codepoint = lead & 0x07;
    } else {
        return 1;
    }
    if (i + len > text.size())
        return 1;
    for (size_t k = 1; k < len; k++) {
        const uint8_t cont = text[i + k];
        if ((cont & 0xC0) != 0x80)
            return 1;
        codepoint = (codepoint << 6) | (cont & 0x3F);
    }
    if (codepoint < 0x80)
        return 1;
    return len;
}

}  // namespace

int Painter::draw_wide_char(Point p, const Font& font, Color foreground, Color background, uint32_t codepoint) {
    // Cell: 12 pixels wide, line height high (at least 12), glyph vertically centered.
    const int cell_h = std::max<int>(font.line_height(), wide_glyph_size);
    const int top = (cell_h - wide_glyph_size) / 2;
    const uint8_t* glyph = ui_wide_glyph_lookup(codepoint);

    uint8_t cell[(wide_glyph_size * 24 + 7) / 8]{};  // up to 12 x 24 pixels
    const int rows = std::min<int>(cell_h, 24);
    for (int y = 0; y < wide_glyph_size; y++) {
        for (int x = 0; x < wide_glyph_size; x++) {
            bool on;
            if (glyph) {
                const int gi = y * wide_glyph_size + x;
                on = glyph[gi >> 3] & (1U << (gi & 7));
            } else {
                // Missing glyph: draw a small box (tofu)
                on = (y >= 1 && y <= 10) && (x >= 2 && x <= 9) && (y == 1 || y == 10 || x == 2 || x == 9);
            }
            if (on && (top + y) < rows) {
                const int ci = (top + y) * wide_glyph_size + x;
                cell[ci >> 3] |= 1U << (ci & 7);
            }
        }
    }
    display.draw_bitmap(p, {wide_glyph_size, rows}, cell, foreground, background);
    return wide_glyph_size;
}

int Painter::draw_string(Point p, const Style& style, std::string_view text) {
    return draw_string(p, style.font, style.foreground, style.background, text);
}

int Painter::draw_string(
    Point p,
    const Font& font,
    Color foreground,
    Color background,
    std::string_view text) {
    bool escape = false;
    size_t width = 0;
    Color pen = foreground;

    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (escape) {
            if (c < std::size(term_colors))
                pen = term_colors[(uint8_t)c];
            else
                pen = foreground;
            escape = false;
        } else {
            if (c == '\x1B') {
                escape = true;
            } else {
                // UTF-8 multi byte sequence (Japanese etc.)
                uint32_t codepoint = 0;
                const size_t seq_len = utf8_decode(text, i, codepoint);
                if (seq_len > 1) {
                    i += seq_len - 1;
                    if (codepoint < 0x100) {
                        const auto glyph = font.glyph((char)codepoint);
                        display.draw_glyph(p, glyph, pen, background);
                        p += glyph.advance();
                        width += glyph.advance().x();
                    } else {
                        const auto advance = draw_wide_char(p, font, pen, background, codepoint);
                        p += {advance, 0};
                        width += advance;
                    }
                    continue;
                }

                const auto glyph = font.glyph(c);
                display.draw_glyph(p, glyph, pen, background);
                const auto advance = glyph.advance();
                p += advance;
                width += advance.x();
            }
        }
    }

    return width;
}

void Painter::draw_bitmap(Point p, const Bitmap& bitmap, Color foreground, Color background) {
    // If bright foreground colors on white background, darken the foreground color to improve visibility
    if ((background.v == ui::Color::white().v) && (foreground.to_greyscale() > 146))
        foreground = foreground.dark();

    display.draw_bitmap(p, bitmap.size, bitmap.data, foreground, background);
}

void Painter::draw_hline(Point p, int width, Color c) {
    display.fill_rectangle({p, {width, 1}}, c);
}

void Painter::draw_vline(Point p, int height, Color c) {
    display.fill_rectangle({p, {1, height}}, c);
}

void Painter::draw_rectangle(Rect r, Color c) {
    draw_hline(r.location(), r.width(), c);
    draw_vline({r.left(), r.top() + 1}, r.height() - 2, c);
    draw_vline({r.left() + r.width() - 1, r.top() + 1}, r.height() - 2, c);
    draw_hline({r.left(), r.top() + r.height() - 1}, r.width(), c);
}

void Painter::fill_rectangle(Rect r, Color c) {
    display.fill_rectangle(r, c);
}

void Painter::fill_rectangle_unrolled8(Rect r, Color c) {
    display.fill_rectangle_unrolled8(r, c);
}

void Painter::paint_widget_tree(Widget* w) {
    if (ui::is_dirty()) {
        paint_widget(w);
        ui::dirty_clear();
    }
}

void Painter::paint_widget(Widget* w) {
    if (w->hidden()) {
        // Mark widget (and all children) as not drawn.
        w->drawn(false);
    } else {
        // Mark this widget as drawn and recurse.
        w->drawn(true);

        if (w->dirty()) {
            w->paint(*this);
            // Force-paint all children.
            for (const auto child : w->children()) {
                child->set_dirty();
                paint_widget(child);
            }
            w->set_clean();
        } else {
            // Selectively paint all children.
            for (const auto child : w->children()) {
                paint_widget(child);
            }
        }
    }
}

} /* namespace ui */
