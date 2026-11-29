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

#include "ui_jrx_receiver.hpp"

#include "audio.hpp"
#include "baseband_api.hpp"
#include "file_path.hpp"
#include "portapack.hpp"
#include "portapack_persistent_memory.hpp"
#include "rtc_time.hpp"
#include "string_format.hpp"
#include "ui_fileman.hpp"
#include "ui_painter.hpp"

#include "jrx_log.hpp"

#include <algorithm>
#include <cstring>

using namespace portapack;

namespace ui {

namespace {

constexpr int32_t squelch_min_db = -120;  // = squelch off
constexpr int32_t squelch_max_db = 0;
constexpr int32_t squelch_hysteresis_db = 6;
constexpr uint8_t squelch_hang_ticks = 5;  // x 100 ms: stay open through short dips
constexpr uint32_t scan_hold_ticks = 20;   // x 100 ms after the signal is gone
constexpr size_t max_memory_entries = 100;
constexpr size_t max_logged = 200;

// Gain presets: LNA, VGA, AMP
struct GainPreset {
    uint8_t lna;
    uint8_t vga;
    bool amp;
};
constexpr GainPreset gain_presets[] = {
    {16, 20, false},  // 1: next to strong transmitters
    {24, 28, false},  // 2
    {32, 32, false},  // 3: the Mayhem default
    {40, 36, false},  // 4
    {40, 40, true},   // 5: weak signals, RF amp on
};
constexpr uint32_t gain_level_count = 5;

std::string step_text(uint32_t step) {
    switch (step) {
        case 6250:
            return "6.25k";
        case 8330:
            return "8.33k";
        case 12500:
            return "12.5k";
        default:
            break;
    }
    if (step >= 1000000)
        return to_string_dec_uint(step / 1000000) + "M";
    return to_string_dec_uint(step / 1000) + "k";
}

std::string mhz_text(rf::Frequency f, int decimals) {
    char buf[24];
    jrx::format_mhz(f, buf, sizeof(buf), decimals);
    return buf;
}

// Cut a UTF-8 string to at most max_bytes without splitting a character.
std::string utf8_truncate(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes)
        return s;
    size_t n = max_bytes;
    while (n > 0 && (static_cast<uint8_t>(s[n]) & 0xC0) == 0x80)
        n--;
    return s.substr(0, n);
}

jrx::Demod demod_for_entry(const freqman_entry& e, jrx::Demod fallback) {
    if (is_invalid(e.modulation))
        return fallback;
    switch (e.modulation) {
        case 0:                                                             // AM
            return (e.bandwidth == 1) ? jrx::Demod::AMN : jrx::Demod::SAM;  // 9k AM: synchronous
        case 1:                                                             // NFM
            return (is_valid(e.bandwidth) && e.bandwidth >= 3) ? jrx::Demod::FM : jrx::Demod::FMN;
        case 2:  // WFM
            return jrx::Demod::WFM;
        default:
            return fallback;
    }
}

void demod_to_entry(jrx::Demod d, freqman_entry& e) {
    switch (d) {
        case jrx::Demod::AM:
        case jrx::Demod::SAM:
            e.modulation = 0;
            e.bandwidth = 0;
            break;
        case jrx::Demod::AMN:
            e.modulation = 0;
            e.bandwidth = 1;
            break;
        case jrx::Demod::FMN:
            e.modulation = 1;
            e.bandwidth = 0;
            break;
        case jrx::Demod::FM:
            e.modulation = 1;
            e.bandwidth = 3;
            break;
        case jrx::Demod::WFM:
            e.modulation = 2;
            e.bandwidth = 0;
            break;
    }
}

std::string now_text() {
    rtc::RTC datetime;
    rtc_time::now(datetime);
    return to_string_dec_uint(datetime.month(), 2, '0') + "/" +
           to_string_dec_uint(datetime.day(), 2, '0') + " " +
           to_string_dec_uint(datetime.hour(), 2, '0') + ":" +
           to_string_dec_uint(datetime.minute(), 2, '0');
}

}  // namespace

/* JrxFrequencyDisplay ***************************************************/

// Segment layout (a..g) for 0-9.
static constexpr uint8_t seven_seg[10] = {
    0b00111111, 0b00000110, 0b01011011, 0b01001111, 0b01100110,
    0b01101101, 0b01111101, 0b00000111, 0b01111111, 0b01101111};

JrxFrequencyDisplay::JrxFrequencyDisplay(Rect parent_rect)
    : Widget{parent_rect} {
}

void JrxFrequencyDisplay::set(rf::Frequency f) {
    if (f != frequency_) {
        frequency_ = f;
        set_dirty();
    }
}

void JrxFrequencyDisplay::set_color(Color c) {
    if (c.v != color_.v) {
        color_ = c;
        set_dirty();
    }
}

void JrxFrequencyDisplay::draw_digit(Painter& painter, Point p, int digit, int w, int h, int t, Color c) {
    const uint8_t seg = (digit >= 0 && digit <= 9) ? seven_seg[digit] : 0;
    const int hh = h / 2;
    // a, b, c, d, e, f, g
    const Rect segs[7] = {
        {p.x() + t, p.y(), w - 2 * t, t},
        {p.x() + w - t, p.y() + t, t, hh - t},
        {p.x() + w - t, p.y() + hh + 1, t, hh - t - 1},
        {p.x() + t, p.y() + h - t, w - 2 * t, t},
        {p.x(), p.y() + hh + 1, t, hh - t - 1},
        {p.x(), p.y() + t, t, hh - t},
        {p.x() + t, p.y() + hh - t / 2, w - 2 * t, t},
    };
    for (int s = 0; s < 7; s++) {
        if (seg & (1 << s))
            painter.fill_rectangle(segs[s], c);
    }
}

void JrxFrequencyDisplay::paint(Painter& painter) {
    const auto r = screen_rect();
    painter.fill_rectangle(r, Color::black());

    // Digits: MMMM.kkk + small hh (10 Hz)
    uint64_t hz = frequency_ > 0 ? frequency_ : 0;
    const uint32_t mhz = hz / 1000000;
    const uint32_t khz = (hz / 1000) % 1000;
    const uint32_t tens = (hz / 10) % 100;

    constexpr int w = 22, h = 38, t = 4, gap = 4;
    constexpr int small_w = 10, small_h = 18, small_t = 2;
    // total: 4 big + dot + 3 big + small 2
    const int total = 7 * (w + gap) + 8 + 2 * (small_w + 3);
    int x = r.left() + (r.width() - total) / 2;
    const int y = r.top() + 2;

    int digits_mhz[4] = {
        (int)(mhz / 1000) % 10, (int)(mhz / 100) % 10, (int)(mhz / 10) % 10, (int)mhz % 10};
    bool leading = true;
    for (int i = 0; i < 4; i++) {
        if (leading && digits_mhz[i] == 0 && i < 3) {
            x += w + gap;
            continue;
        }
        leading = false;
        draw_digit(painter, {x, y}, digits_mhz[i], w, h, t, color_);
        x += w + gap;
    }
    // dot
    painter.fill_rectangle({x, y + h - t, t + 1, t}, color_);
    x += 8;
    const int digits_khz[3] = {(int)(khz / 100), (int)(khz / 10) % 10, (int)khz % 10};
    for (int i = 0; i < 3; i++) {
        draw_digit(painter, {x, y}, digits_khz[i], w, h, t, color_);
        x += w + gap;
    }
    // small 10 Hz digits, dimmer
    const Color dim = (tens == 0) ? Color::dark_grey() : color_;
    draw_digit(painter, {x, y + h - small_h}, tens / 10, small_w, small_h, small_t, dim);
    x += small_w + 3;
    draw_digit(painter, {x, y + h - small_h}, tens % 10, small_w, small_h, small_t, dim);
}

bool JrxFrequencyDisplay::on_touch(const TouchEvent event) {
    if (event.type == TouchEvent::Type::End && on_touch_select)
        on_touch_select();
    return true;
}

/* JrxSignalMeter ********************************************************/

JrxSignalMeter::JrxSignalMeter(Rect parent_rect)
    : Widget{parent_rect} {
}

void JrxSignalMeter::set(int32_t db, int32_t squelch_db, bool open) {
    if (db > peak_db_) {
        peak_db_ = db;
        peak_hold_ = 10;
    } else if (peak_hold_ > 0) {
        peak_hold_--;
    } else if (peak_db_ > db) {
        peak_db_ -= 2;
    }
    if (db != db_ || squelch_db != squelch_db_ || open != open_ || peak_hold_ == 0) {
        db_ = db;
        squelch_db_ = squelch_db;
        open_ = open;
        set_dirty();
    }
}

void JrxSignalMeter::paint(Painter& painter) {
    const auto r = screen_rect();
    painter.fill_rectangle(r, Color::black());

    // Label area "S" + bar + "-62dB"
    constexpr int label_w = 16;
    constexpr int value_w = 6 * 8;
    const int bar_x = r.left() + label_w;
    const int bar_w = r.width() - label_w - value_w - 4;
    const int bar_y = r.top() + 2;
    const int bar_h = 10;

    painter.draw_string({r.left() + 2, r.top()}, *Theme::getInstance()->fg_light, "S");

    // map -120..-20 dB -> 0..bar_w
    auto x_of = [&](int32_t db) {
        db = std::clamp<int32_t>(db, -120, -20);
        return (int)((db + 120) * bar_w / 100);
    };

    const int fill = x_of(db_);
    // gradient: green -> yellow -> red
    for (int i = 0; i < bar_w; i += 3) {
        Color c;
        if (i < fill) {
            if (i < bar_w * 6 / 10)
                c = Color::green();
            else if (i < bar_w * 8 / 10)
                c = Color::yellow();
            else
                c = Color::red();
        } else {
            c = Color::dark_grey();
        }
        painter.fill_rectangle({bar_x + i, bar_y, 2, bar_h}, c);
    }
    // peak marker
    const int px = x_of(peak_db_);
    painter.fill_rectangle({bar_x + std::min(px, bar_w - 2), bar_y, 2, bar_h}, Color::white());

    // squelch marker (triangle like tick under the bar)
    if (squelch_db_ > squelch_min_db) {
        const int sx = bar_x + x_of(squelch_db_);
        painter.fill_rectangle({sx - 1, bar_y + bar_h + 1, 3, 6}, Color::orange());
    }

    // scale ticks: S1 S3 S5 S7 S9 (every ~12 dB from -112) and +20 +40
    for (int s = 1; s <= 9; s += 2) {
        const int sx = bar_x + x_of(-121 + s * 6 + 6 * (s - 1));
        painter.fill_rectangle({sx, bar_y + bar_h + 1, 1, 3}, Color::grey());
    }

    const std::string value = to_string_dec_int(db_, 4) + "dB";
    const Style& st = open_ ? *Theme::getInstance()->fg_green : *Theme::getInstance()->fg_light;
    painter.draw_string({r.right() - value_w, r.top() + 2}, st, value);
}

/* JrxFunctionKeys *******************************************************/

JrxFunctionKeys::JrxFunctionKeys(Rect parent_rect)
    : Widget{parent_rect} {
}

void JrxFunctionKeys::set_label(size_t index, const std::string& label) {
    if (index < key_count && labels_[index] != label) {
        labels_[index] = label;
        set_dirty();
    }
}

void JrxFunctionKeys::set_cursor(size_t index, bool editing) {
    if (index != cursor_ || editing != editing_) {
        cursor_ = index;
        editing_ = editing;
        set_dirty();
    }
}

void JrxFunctionKeys::paint(Painter& painter) {
    const auto r = screen_rect();
    const int kw = r.width() / 4;
    const int kh = r.height() / 2;
    for (size_t i = 0; i < key_count; i++) {
        const int col = i % 4;
        const int row = i / 4;
        const Rect kr{r.left() + col * kw, r.top() + row * kh, kw - 1, kh - 1};
        Color bg = Color::dark_blue();
        Color fg = Color::white();
        if (i == cursor_) {
            bg = editing_ ? Color::yellow() : Color::cyan();
            fg = Color::black();
        }
        painter.fill_rectangle(kr, bg);
        // centre the label: Japanese glyphs are 12 px, ASCII 8 px
        int text_w = 0;
        const auto& s = labels_[i];
        for (size_t k = 0; k < s.size(); k++) {
            const uint8_t c = s[k];
            if (c < 0x80)
                text_w += 8;
            else if ((c & 0xE0) == 0xE0)
                text_w += 12;  // 3 byte UTF-8 (Japanese)
            else if ((c & 0xE0) == 0xC0)
                text_w += 8;
        }
        const int tx = kr.left() + std::max(0, (kr.width() - text_w) / 2);
        const int ty = kr.top() + (kr.height() - 16) / 2;
        painter.draw_string({tx, ty}, Style{ui::font::fixed_8x16, bg, fg}, s);
    }
}

bool JrxFunctionKeys::on_touch(const TouchEvent event) {
    if (event.type != TouchEvent::Type::End)
        return true;
    const auto r = screen_rect();
    const int col = (event.point.x() - r.left()) * 4 / r.width();
    const int row = (event.point.y() - r.top()) * 2 / r.height();
    const size_t index = std::clamp(row, 0, 1) * 4 + std::clamp(col, 0, 3);
    if (on_touch_key)
        on_touch_key(index);
    return true;
}

/* JrxListView ***********************************************************/

JrxListView::JrxListView(NavigationView& nav, const std::string& title)
    : nav_{nav}, title_{title} {
    add_children({&menu_view});
}

void JrxListView::add_item(const std::string& text, Color color, std::function<void()> action) {
    menu_view.add_item({text, color, nullptr, [this, action](KeyEvent) {
                            jrx::log("list select");
                            // Run the action after this view is gone.
                            nav_.set_on_pop(action);
                            nav_.pop();
                        }});
}

void JrxListView::focus() {
    menu_view.focus();
}

/* JrxReceiverView *******************************************************/

JrxReceiverView::JrxReceiverView(NavigationView& nav)
    : nav_{nav} {
    jrx::log("rx: open");
    // A baseband image must be running before the waterfall is added.
    baseband::run_image(portapack::spi_flash::image_tag_wideband_spectrum);

    add_children({&text_band,
                  &text_mode,
                  &freq_display,
                  &text_channel,
                  &meter,
                  &text_status,
                  &keys,
                  &text_help,
                  &waterfall});

    set_focusable(true);

    // Sanitize stored settings
    if (band_index_ >= jrx::band_count)
        band_index_ = 1;
    if (demod_index_ >= jrx::demod_count)
        demod_index_ = static_cast<uint32_t>(band().demod);
    if (jrx::steps[jrx::step_index(step_hz_)] != step_hz_)
        step_hz_ = band().step;
    squelch_db_ = std::clamp<int32_t>(squelch_db_, squelch_min_db, squelch_max_db);
    if (gain_level_ < 1 || gain_level_ > gain_level_count)
        gain_level_ = 3;

    auto f = receiver_model.target_frequency();
    if (f < band().lo || f > band().hi)
        f = band().lo;
    receiver_model.set_target_frequency(f);

    text_band.set_style(Theme::getInstance()->fg_yellow);
    text_mode.set_style(Theme::getInstance()->fg_cyan);
    text_channel.set_style(Theme::getInstance()->fg_green);
    text_help.set_style(Theme::getInstance()->fg_medium);

    freq_display.on_touch_select = [this]() {
        if (memory_mode_ || scan_ != ScanState::Off)
            return;
        auto keypad = nav_.push<FrequencyKeypadView>(receiver_model.target_frequency());
        keypad->on_changed = [this](rf::Frequency f) {
            band_index_ = jrx::band_for_frequency(f);
            set_frequency(f);
            update_all();
        };
    };

    keys.on_touch_key = [this](size_t index) {
        if (editing_ && index == cursor_) {
            editing_ = false;
            update_labels();
            return;
        }
        editing_ = false;
        cursor_ = index;
        activate_key(index);
    };

    waterfall.on_select = [this](int32_t offset) {
        if (memory_mode_ || scan_ != ScanState::Off)
            return;
        set_frequency(receiver_model.target_frequency() + offset * receiver_model.frequency_step());
    };

    if (memory_mode_) {
        load_memory_file();
        if (memory_.empty())
            memory_mode_ = false;
    }

    audio::output::start();
    start_demod();

    if (memory_mode_)
        select_memory(memory_index_);

    update_all();
    jrx::log("rx: open done f=" + to_string_dec_uint(receiver_model.target_frequency()));
}

JrxReceiverView::~JrxReceiverView() {
    jrx::log("rx: close");
    receiver_model.set_hidden_offset(0);
    audio::output::stop();
    receiver_model.disable();
    baseband::shutdown();
}

void JrxReceiverView::set_parent_rect(Rect new_parent_rect) {
    View::set_parent_rect(new_parent_rect);
    const ui::Rect waterfall_rect{0, header_height, new_parent_rect.width(), new_parent_rect.height() - header_height};
    waterfall.set_parent_rect(waterfall_rect);
}

void JrxReceiverView::focus() {
    Widget::focus();
}

/* Radio ****************************************************************/

void JrxReceiverView::start_demod() {
    jrx::log("start_demod " + to_string_dec_uint(demod_index_));
    const auto& info = jrx::demod_info(static_cast<jrx::Demod>(demod_index_));
    const auto mode = static_cast<ReceiverModel::Mode>(info.receiver_mode);

    waterfall.stop();
    audio::output::mute();
    baseband::shutdown();

    portapack::spi_flash::image_tag_t image_tag;
    switch (mode) {
        case ReceiverModel::Mode::AMAudio:
            image_tag = portapack::spi_flash::image_tag_am_audio;
            break;
        case ReceiverModel::Mode::WidebandFMAudio:
            image_tag = portapack::spi_flash::image_tag_wfm_audio;
            break;
        case ReceiverModel::Mode::NarrowbandFMAudio:
        default:
            image_tag = portapack::spi_flash::image_tag_nfm_audio;
            break;
    }
    baseband::run_image(image_tag);

    receiver_model.set_modulation(mode);
    receiver_model.set_sampling_rate(3072000);
    receiver_model.set_baseband_bandwidth(1750000);
    receiver_model.set_frequency_step(step_hz_);
    apply_demod();
    receiver_model.enable();
    apply_gain();

    squelch_open_ = false;
    audio::output::mute();
    waterfall.start();
    jrx::log("start_demod done");
}

void JrxReceiverView::apply_demod() {
    const auto& info = jrx::demod_info(static_cast<jrx::Demod>(demod_index_));
    switch (static_cast<ReceiverModel::Mode>(info.receiver_mode)) {
        case ReceiverModel::Mode::AMAudio:
            receiver_model.set_am_squelch_level(0);  // squelch is done here, by level
            receiver_model.set_am_configuration(info.config_index);
            break;
        case ReceiverModel::Mode::WidebandFMAudio:
            receiver_model.set_wfm_configuration(info.config_index);
            break;
        case ReceiverModel::Mode::NarrowbandFMAudio:
        default:
            receiver_model.set_squelch_level(0);  // noise squelch off, level squelch here
            receiver_model.set_nbfm_configuration(info.config_index);
            break;
    }
}

void JrxReceiverView::apply_gain() {
    const auto& g = gain_presets[std::clamp<uint32_t>(gain_level_, 1, gain_level_count) - 1];
    receiver_model.set_lna(g.lna);
    receiver_model.set_vga(g.vga);
    receiver_model.set_rf_amp(g.amp);
}

rf::Frequency JrxReceiverView::snap_to_band(rf::Frequency f) const {
    const auto& b = band();
    if (band_index_ == 0 || step_hz_ == 0)
        return f;
    if (f < b.lo || f > b.hi)
        return f;
    const auto n = (f - b.lo + step_hz_ / 2) / step_hz_;
    return b.lo + n * step_hz_;
}

void JrxReceiverView::set_frequency(rf::Frequency f) {
    f = std::clamp<rf::Frequency>(f, 1000000, 6000000000LL);
    receiver_model.set_target_frequency(f);
    freq_display.set(f);
    update_status();
}

void JrxReceiverView::tune_steps(int32_t steps) {
    const auto& b = band();
    rf::Frequency f = snap_to_band(receiver_model.target_frequency()) + (rf::Frequency)steps * step_hz_;
    if (band_index_ != 0) {
        if (f > b.hi)
            f = b.lo;
        else if (f < b.lo)
            f = b.hi - ((b.hi - b.lo) % step_hz_);
    }
    set_frequency(f);
}

void JrxReceiverView::select_band(size_t index) {
    jrx::log("select_band " + to_string_dec_uint(index));
    if (index >= jrx::band_count)
        return;
    scan_stop();
    band_index_ = index;
    memory_mode_ = false;
    const auto& b = band();
    step_hz_ = b.step;
    const bool demod_changed = demod_index_ != static_cast<uint32_t>(b.demod);
    demod_index_ = static_cast<uint32_t>(b.demod);
    if (demod_changed)
        start_demod();
    receiver_model.set_frequency_step(step_hz_);
    auto f = receiver_model.target_frequency();
    if (f < b.lo || f > b.hi)
        f = b.lo;
    set_frequency(snap_to_band(f));
    update_all();
}

/* Memory ***************************************************************/

void JrxReceiverView::load_memory_file() {
    jrx::log("load_memory " + memory_file_);
    memory_.clear();
    freqman_load_options options{};
    options.max_entries = max_memory_entries;
    options.load_ranges = false;
    options.load_repeaters = false;
    load_freqman_file(memory_file_, memory_, options);
    if (memory_index_ >= memory_.size())
        memory_index_ = 0;
}

void JrxReceiverView::select_memory(size_t index) {
    jrx::log("select_memory " + to_string_dec_uint(index) + "/" + to_string_dec_uint(memory_.size()));
    if (memory_.empty()) {
        text_channel.set("");
        return;
    }
    memory_index_ = index % memory_.size();
    const auto& e = *memory_[memory_index_];

    const auto f = e.frequency_a;
    const auto new_band = jrx::band_for_frequency(f);
    const auto demod = demod_for_entry(e, jrx::bands[new_band].demod);
    band_index_ = new_band;
    if (static_cast<uint32_t>(demod) != demod_index_) {
        demod_index_ = static_cast<uint32_t>(demod);
        start_demod();
    }
    set_frequency(f);
    text_channel.set(to_string_dec_uint(memory_index_ + 1, 3, '0') + " " + e.description);
    update_labels();
}

void JrxReceiverView::store_current_frequency() {
    jrx::log("store");
    freqman_entry e{};
    e.frequency_a = receiver_model.target_frequency();
    e.type = freqman_type::Single;
    demod_to_entry(static_cast<jrx::Demod>(demod_index_), e);
    e.description = utf8_truncate("登録 " + now_text(), freqman_max_desc_size);

    FreqmanDB db;
    if (!db.open(get_freqman_path(memory_file_), true)) {
        nav_.display_modal("エラー", "メモリーファイルを\n開けません");
        return;
    }
    db.append_entry(e);
    db.close();
    load_memory_file();
    nav_.display_modal("登録", mhz_text(e.frequency_a, 4) + "MHz を\n" + memory_file_ + " に登録しました");
}

void JrxReceiverView::log_found_frequency(rf::Frequency f) {
    jrx::log("found " + to_string_dec_uint(f));
    const uint32_t key = static_cast<uint32_t>(f / 100);
    if (std::find(logged_.begin(), logged_.end(), key) != logged_.end())
        return;
    if (logged_.size() >= max_logged)
        logged_.erase(logged_.begin());
    logged_.push_back(key);

    freqman_entry e{};
    e.frequency_a = f;
    e.type = freqman_type::Single;
    demod_to_entry(static_cast<jrx::Demod>(demod_index_), e);
    e.description = utf8_truncate("発見 " + now_text(), freqman_max_desc_size);

    FreqmanDB db;
    if (db.open(get_freqman_path("JRX_FOUND"), true)) {
        db.append_entry(e);
        db.close();
    }
}

void JrxReceiverView::memory_menu() {
    jrx::log("memory_menu");
    scan_stop();
    auto list = nav_.push<JrxListView>("メモリー");
    list->add_item("[ファイル選択] " + memory_file_, Color::yellow(), [this]() {
        auto open_view = nav_.push<FileLoadView>(".TXT");
        open_view->push_dir(freqman_dir);
        open_view->on_changed = [this](std::filesystem::path path) {
            memory_file_ = path.stem().string();
            memory_index_ = 0;
            load_memory_file();
            if (!memory_.empty()) {
                memory_mode_ = true;
                select_memory(0);
            }
            update_all();
        };
    });
    list->add_item("[今の周波数を登録]", Color::yellow(), [this]() {
        store_current_frequency();
        update_all();
    });
    list->add_item("[サーチで見つけた周波数]", Color::yellow(), [this]() {
        memory_file_ = "JRX_FOUND";
        memory_index_ = 0;
        load_memory_file();
        if (!memory_.empty()) {
            memory_mode_ = true;
            select_memory(0);
        } else {
            nav_.display_modal("メモリー", "まだ見つかった周波数が\nありません");
        }
        update_all();
    });

    if (memory_.empty())
        load_memory_file();
    for (size_t i = 0; i < memory_.size(); i++) {
        const auto& e = *memory_[i];
        list->add_item(
            to_string_dec_uint(i + 1, 3, '0') + " " + mhz_text(e.frequency_a, 3) + " " + e.description,
            Color::white(),
            [this, i]() {
                memory_mode_ = true;
                select_memory(i);
                update_all();
            });
    }
    if (memory_mode_)
        list->set_highlighted(3 + memory_index_);
}

/* Scan *****************************************************************/

void JrxReceiverView::scan_start() {
    jrx::log("scan_start");
    if (memory_mode_ && memory_.empty())
        return;
    if (!memory_mode_ && band_index_ == 0) {
        nav_.display_modal("スキャン", "フリー（全帯域）では\nサーチできません。\n先にバンドを選んでください");
        return;
    }
    editing_ = false;
    scan_ = ScanState::Moving;
    squelch_open_ = false;
    audio::output::mute();
    scan_next();
    update_all();
}

void JrxReceiverView::scan_stop() {
    jrx::log("scan_stop");
    if (scan_ == ScanState::Off)
        return;
    scan_ = ScanState::Off;
    update_all();
}

void JrxReceiverView::scan_next() {
    if (memory_mode_)
        select_memory((memory_index_ + memory_.size() + scan_dir_) % memory_.size());
    else
        tune_steps(scan_dir_);
    scan_ = ScanState::Moving;
}

void JrxReceiverView::on_statistics(const ChannelStatistics& statistics) {
    const int32_t db = statistics.max_db;
    last_db_ = db;

    // Level squelch with hysteresis
    bool open;
    if (squelch_db_ <= squelch_min_db)
        open = true;
    else if (squelch_open_) {
        // Close only after the level stayed low for a while (no chopping)
        if (db >= squelch_db_ - squelch_hysteresis_db)
            squelch_hang_ = 0;
        else if (squelch_hang_ < squelch_hang_ticks)
            squelch_hang_++;
        open = squelch_hang_ < squelch_hang_ticks;
    } else {
        open = db >= squelch_db_;
        squelch_hang_ = 0;
    }

    switch (scan_) {
        case ScanState::Off:
            break;
        case ScanState::Moving:
            // statistics still contain the previous channel
            scan_ = ScanState::Sampling;
            open = false;
            break;
        case ScanState::Sampling:
            if (db >= squelch_db_ && squelch_db_ > squelch_min_db) {
                scan_ = ScanState::Holding;
                hold_ticks_ = 0;
                if (!memory_mode_)
                    log_found_frequency(receiver_model.target_frequency());
                update_status();
            } else {
                open = false;
                scan_next();
            }
            break;
        case ScanState::Holding:
            if (open) {
                hold_ticks_ = 0;
            } else if (++hold_ticks_ >= scan_hold_ticks) {
                scan_next();
                update_status();
            }
            break;
    }

    if (open != squelch_open_) {
        squelch_open_ = open;
        if (open)
            audio::output::unmute();
        else
            audio::output::mute();
        update_status();
    }

    meter.set(db, squelch_db_, squelch_open_);
    freq_display.set_color(squelch_open_ ? Color::green() : Color::white());
}

/* UI *******************************************************************/

bool JrxReceiverView::on_key(const KeyEvent key) {
    jrx::log("key " + to_string_dec_uint((uint8_t)key) + " cursor=" + to_string_dec_uint(cursor_) + (editing_ ? " edit" : ""));
    if (key == KeyEvent::Back || key == KeyEvent::Dfu)
        return false;

    if (editing_) {
        switch (key) {
            case KeyEvent::Up:
                edit_value(1);
                return true;
            case KeyEvent::Down:
                edit_value(-1);
                return true;
            default:
                editing_ = false;
                update_labels();
                return true;
        }
    }

    switch (key) {
        case KeyEvent::Left:
            cursor_ = (cursor_ + JrxFunctionKeys::key_count - 1) % JrxFunctionKeys::key_count;
            update_labels();
            return true;
        case KeyEvent::Right:
            cursor_ = (cursor_ + 1) % JrxFunctionKeys::key_count;
            update_labels();
            return true;
        case KeyEvent::Up:
        case KeyEvent::Down: {
            int v = receiver_model.normalized_headphone_volume();
            v = std::clamp(v + (key == KeyEvent::Up ? 3 : -3), 0, 99);
            receiver_model.set_normalized_headphone_volume(v);
            update_status();
            return true;
        }
        case KeyEvent::Select:
            activate_key(cursor_);
            return true;
        default:
            return false;
    }
}

bool JrxReceiverView::on_encoder(const EncoderEvent delta) {
    jrx::log("dial " + to_string_dec_int(delta) + " f=" + to_string_dec_uint(receiver_model.target_frequency()));
    if (delta == 0)
        return true;
    if (editing_) {
        edit_value(delta);
        return true;
    }
    if (scan_ != ScanState::Off) {
        scan_dir_ = delta > 0 ? 1 : -1;
        if (scan_ == ScanState::Holding)
            scan_next();  // skip this channel
        return true;
    }
    if (memory_mode_) {
        if (!memory_.empty())
            select_memory((memory_index_ + memory_.size() * 4 + delta) % memory_.size());
        return true;
    }
    tune_steps(delta);
    return true;
}

void JrxReceiverView::activate_key(size_t index) {
    jrx::log("activate " + to_string_dec_uint(index));
    switch (index) {
        case KEY_VFO_MEM:
            scan_stop();
            if (!memory_mode_) {
                if (memory_.empty())
                    load_memory_file();
                if (memory_.empty()) {
                    nav_.display_modal("メモリー", "メモリーが空です。\n「メモリ」キーから\nファイルを選んでください");
                    return;
                }
                memory_mode_ = true;
                select_memory(memory_index_);
            } else {
                memory_mode_ = false;
                text_channel.set("");
            }
            update_all();
            break;

        case KEY_BAND: {
            scan_stop();
            auto list = nav_.push<JrxListView>("バンド選択");
            for (size_t i = 0; i < jrx::band_count; i++) {
                list->add_item(jrx::bands[i].name, i == band_index_ ? Color::green() : Color::white(), [this, i]() {
                    select_band(i);
                });
            }
            list->set_highlighted(band_index_);
            break;
        }

        case KEY_MODE:
        case KEY_STEP:
        case KEY_SQL:
        case KEY_GAIN:
            editing_ = !editing_;
            update_labels();
            break;

        case KEY_SCAN:
            if (scan_ != ScanState::Off)
                scan_stop();
            else
                scan_start();
            break;

        case KEY_MEMORY:
            memory_menu();
            break;

        default:
            break;
    }
    update_help();
}

void JrxReceiverView::edit_value(int32_t delta) {
    jrx::log("edit " + to_string_dec_uint(cursor_) + " " + to_string_dec_int(delta));
    const int32_t dir = delta > 0 ? 1 : -1;
    switch (cursor_) {
        case KEY_MODE:
            demod_index_ = (demod_index_ + jrx::demod_count + dir) % jrx::demod_count;
            start_demod();
            break;
        case KEY_STEP: {
            const auto i = std::clamp<int32_t>((int32_t)jrx::step_index(step_hz_) + dir, 0, (int32_t)jrx::step_count - 1);
            step_hz_ = jrx::steps[i];
            receiver_model.set_frequency_step(step_hz_);
            break;
        }
        case KEY_SQL:
            squelch_db_ = std::clamp<int32_t>(squelch_db_ + delta, squelch_min_db, squelch_max_db);
            break;
        case KEY_GAIN:
            gain_level_ = std::clamp<int32_t>((int32_t)gain_level_ + dir, 1, gain_level_count);
            apply_gain();
            break;
        default:
            editing_ = false;
            break;
    }
    update_labels();
    update_status();
}

void JrxReceiverView::update_all() {
    freq_display.set(receiver_model.target_frequency());
    update_labels();
    update_status();
    update_help();
}

void JrxReceiverView::update_labels() {
    const auto& info = jrx::demod_info(static_cast<jrx::Demod>(demod_index_));

    text_band.set(memory_mode_ ? std::string("MEM ") + memory_file_ : band().name);
    text_mode.set(std::string(info.name) + " " + step_text(step_hz_));

    keys.set_label(KEY_VFO_MEM, memory_mode_ ? "MEM" : "VFO");
    keys.set_label(KEY_BAND, "バンド");
    keys.set_label(KEY_MODE, editing_ && cursor_ == KEY_MODE ? info.name : "モード");
    keys.set_label(KEY_STEP, editing_ && cursor_ == KEY_STEP ? step_text(step_hz_) : "ステップ");
    keys.set_label(KEY_SQL, editing_ && cursor_ == KEY_SQL
                                ? (squelch_db_ <= squelch_min_db ? std::string("OFF") : to_string_dec_int(squelch_db_))
                                : "SQL");
    keys.set_label(KEY_SCAN, scan_ != ScanState::Off ? "停止" : (memory_mode_ ? "Mスキャン" : "サーチ"));
    keys.set_label(KEY_GAIN, editing_ && cursor_ == KEY_GAIN ? "感度" + to_string_dec_uint(gain_level_) : "感度");
    keys.set_label(KEY_MEMORY, "メモリ");
    keys.set_cursor(cursor_, editing_);

    if (!memory_mode_)
        text_channel.set("");
    update_help();
}

void JrxReceiverView::update_status() {
    std::string s;
    switch (scan_) {
        case ScanState::Off:
            s = squelch_open_ ? "受信中" : "待受";
            break;
        case ScanState::Holding:
            s = memory_mode_ ? "スキャン停止中" : "サーチ停止中";
            break;
        default:
            s = memory_mode_ ? "スキャン中…" : "サーチ中…";
            break;
    }
    // pad to a fixed width so old text is overwritten
    s += " 音量" + to_string_dec_uint(receiver_model.normalized_headphone_volume(), 2) +
         " SQL" + (squelch_db_ <= squelch_min_db ? std::string(" OFF") : to_string_dec_int(squelch_db_, 4)) +
         " 感" + to_string_dec_uint(gain_level_);
    text_status.set(s);
}

void JrxReceiverView::update_help() {
    if (editing_)
        text_help.set("ダイヤル/上下:変更 決定:戻る");
    else if (scan_ != ScanState::Off)
        text_help.set("ダイヤル:スキップ/方向 決定:停止");
    else if (memory_mode_)
        text_help.set("ダイヤル:CH 上下:音量 左右:機能");
    else
        text_help.set("ダイヤル:周波数 上下:音量 左右:機能");
}

}  // namespace ui
