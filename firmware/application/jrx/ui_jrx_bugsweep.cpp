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

#include "ui_jrx_bugsweep.hpp"

#include "audio.hpp"
#include "baseband_api.hpp"
#include "portapack.hpp"
#include "string_format.hpp"
#include "ui_painter.hpp"
#include "theme.hpp"

#include "jrx_bands.hpp"
#include "jrx_log.hpp"

#include <algorithm>
#include <cstring>

using namespace portapack;

namespace ui {

namespace {

// The six common bug frequencies (盗聴6波) come first, then frequencies that
// bug finding companies list as used by other bugs. FM broadcast band
// (76-95 MHz) frequencies are left out: broadcast stations would always
// look like bugs.
const JrxBugChannel channels[] = {
    {39860500, "UHF A"},
    {39945500, "UHF B"},
    {39903000, "UHF C"},
    {13997000, "VHF A"},
    {14000000, "VHF B"},
    {13994000, "VHF C"},
    // UHF
    {31115500, "UHF"},
    {33925000, "UHF"},
    {34470000, "UHF"},
    {35012500, "UHF"},
    {36182500, "UHF"},
    {36505000, "UHF"},
    {36740000, "UHF"},
    {38042500, "UHF"},
    {38133000, "UHF"},
    {38960500, "UHF"},
    {39064000, "UHF"},
    {39362000, "UHF"},
    {39575000, "UHF"},
    {39660500, "UHF"},
    {39725000, "UHF"},
    {39864500, "UHF"},
    {39960500, "UHF"},
    {40000000, "UHF"},
    {40268500, "UHF"},
    {40421500, "UHF"},
    {40535500, "UHF"},
    {40652000, "UHF"},
    {40721000, "UHF"},
    {41097000, "UHF"},
    {41183500, "UHF"},
    {41279500, "UHF"},
    {41304000, "UHF"},
    {41856300, "UHF"},
    {42863500, "UHF"},
    {44290000, "UHF"},
    {44365000, "UHF"},
    {44488500, "UHF"},
    {44566500, "UHF"},
    {46775000, "UHF"},
    {49860500, "UHF"},
    // VHF
    {2699800, "VHF"},
    {2714500, "VHF"},
    {3092000, "VHF"},
    {3200000, "VHF"},
    {3445000, "VHF"},
    {3666500, "VHF"},
    {4048000, "VHF"},
    {4983000, "VHF"},
    {6161000, "VHF"},
    {7560000, "VHF"},
    {10586000, "VHF"},
    {10988000, "VHF"},
    {11015000, "VHF"},
    {12408500, "VHF"},
    {12409000, "VHF"},
    {13400000, "VHF"},
    {13536500, "VHF"},
    {13660000, "VHF"},
    {13766000, "VHF"},
    {13945000, "VHF"},
    {14005000, "VHF"},
    {14148000, "VHF"},
    {14290000, "VHF"},
    {14307000, "VHF"},
    {14378000, "VHF"},
    {14655000, "VHF"},
    {14989500, "VHF"},
    {15050000, "VHF"},
    {15229000, "VHF"},
    {15333000, "VHF"},
    {15458500, "VHF"},
    {16771000, "VHF"},
    {18282000, "VHF"},
    {22236500, "VHF"},
    {29898000, "VHF"},
    {29932000, "VHF"},
};
constexpr size_t channel_count = sizeof(channels) / sizeof(channels[0]);
constexpr size_t main_count = 6;
constexpr size_t extra_per_cycle = 12;
constexpr int32_t alert_margin_db = 12;  // above the floor = suspicious
constexpr int8_t not_measured = -128;

int8_t levels[channel_count];
size_t extra_cursor = 0;
size_t cycle_pos = 0;

rf::Frequency channel_frequency(size_t i) {
    return static_cast<rf::Frequency>(channels[i].khz10) * 10;
}

std::string mhz3(rf::Frequency f) {
    char buf[20];
    jrx::format_mhz(f, buf, sizeof(buf), 3);
    return buf;
}

}  // namespace

/* JrxBugList ************************************************************/

JrxBugList::JrxBugList(Rect parent_rect)
    : Widget{parent_rect} {
    rows.fill(-1);
}

void JrxBugList::paint(Painter& painter) {
    const auto r = screen_rect();
    painter.fill_rectangle(r, Color::black());
    constexpr int row_h = 18;
    for (size_t i = 0; i < visible_rows; i++) {
        const int y = r.top() + i * row_h;
        const int ch = rows[i];
        if (ch < 0)
            continue;
        const bool measured = levels && levels[ch] != not_measured;
        const int32_t db = measured ? levels[ch] : -120;
        const bool alert = measured && db >= floor_db + alert_margin_db && db > -110;
        const bool sel = (i == selected);

        const Color bg = sel ? Color::dark_blue() : Color::black();
        painter.fill_rectangle({r.left(), y, r.width(), row_h - 1}, bg);
        const Color fg = alert ? Color::red() : (ch < (int)main_count ? Color::white() : Color::light_grey());
        const Style st{ui::font::fixed_8x16, bg, fg};

        // "UHF A 398.605" + bar + level
        const std::string label = std::string(channels[ch].name) + std::string(6 - std::min<size_t>(6, strlen(channels[ch].name)), ' ');
        painter.draw_string({r.left() + 2, y + 1}, st, (ch == current ? ">" : " ") + label + mhz3(channel_frequency(ch)));

        const int bar_x = r.left() + 15 * 8 + 4;
        const int bar_w = r.width() - bar_x - 4 * 8 - 4;
        const int fill = std::clamp<int>((db + 120) * bar_w / 100, 0, bar_w);
        painter.fill_rectangle({bar_x, y + 4, bar_w, 9}, Color::dark_grey());
        painter.fill_rectangle({bar_x, y + 4, fill, 9}, alert ? Color::red() : Color::green());
        painter.draw_string({r.right() - 4 * 8, y + 1}, st, measured ? to_string_dec_int(db, 4) : std::string("  --"));
    }
}

/* JrxBugSweepView *******************************************************/

JrxBugSweepView::JrxBugSweepView(NavigationView& nav)
    : nav_{nav} {
    jrx::log("bug: open");
    baseband::run_image(portapack::spi_flash::image_tag_nfm_audio);

    add_children({&text_status,
                  &text_hint,
                  &list,
                  &freq_display,
                  &meter,
                  &text_big,
                  &text_listen_help,
                  &text_help});
    set_focusable(true);

    for (auto& l : levels)
        l = not_measured;
    extra_cursor = 0;
    cycle_pos = 0;
    list.levels = levels;

    text_status.set_style(Theme::getInstance()->fg_yellow);
    text_hint.set_style(Theme::getInstance()->fg_medium);
    text_big.set_style(Theme::getInstance()->fg_green);
    text_help.set_style(Theme::getInstance()->fg_medium);

    receiver_model.set_modulation(ReceiverModel::Mode::NarrowbandFMAudio);
    receiver_model.set_sampling_rate(3072000);
    receiver_model.set_baseband_bandwidth(1750000);
    receiver_model.set_squelch_level(0);
    receiver_model.set_nbfm_configuration(3);  // 16k: bugs use wide deviation
    receiver_model.set_lna(32);
    receiver_model.set_vga(28);
    receiver_model.set_rf_amp(false);
    receiver_model.enable();

    audio::output::start();
    audio::output::mute();

    set_listening(false);
    tune(0);
}

JrxBugSweepView::~JrxBugSweepView() {
    jrx::log("bug: close");
    audio::output::stop();
    receiver_model.disable();
    baseband::shutdown();
}

void JrxBugSweepView::set_parent_rect(Rect new_parent_rect) {
    View::set_parent_rect(new_parent_rect);
}

void JrxBugSweepView::focus() {
    Widget::focus();
}

void JrxBugSweepView::tune(size_t index) {
    index_ = index % channel_count;
    skip_ = 1;
    samples_ = 0;
    best_db_ = -120;
    receiver_model.set_target_frequency(channel_frequency(index_));
    list.current = index_;
}

void JrxBugSweepView::next_channel() {
    const size_t cycle_len = main_count + extra_per_cycle;
    cycle_pos++;
    if (cycle_pos >= cycle_len) {
        cycle_pos = 0;
        cycles_++;
        update_floor();
        update_rows();
    }
    size_t next;
    if (cycle_pos < main_count) {
        next = cycle_pos;
    } else {
        next = main_count + (extra_cursor % (channel_count - main_count));
        extra_cursor++;
    }
    tune(next);
}

void JrxBugSweepView::update_floor() {
    // Median of all measured channels = the noise floor of this place.
    std::array<int8_t, channel_count> sorted;
    size_t n = 0;
    for (auto l : levels)
        if (l != not_measured)
            sorted[n++] = l;
    if (n == 0)
        return;
    std::sort(sorted.begin(), sorted.begin() + n);
    floor_db_ = sorted[n / 2];
    list.floor_db = floor_db_;
}

void JrxBugSweepView::update_rows() {
    // 6 main channels, then the 3 strongest of the others (relative to floor).
    for (size_t i = 0; i < main_count; i++)
        list.rows[i] = i;
    std::array<int16_t, 3> best{-1, -1, -1};
    for (size_t ch = main_count; ch < channel_count; ch++) {
        for (size_t k = 0; k < best.size(); k++) {
            if (levels[ch] == not_measured)
                break;
            if (best[k] < 0 || levels[ch] > levels[best[k]]) {
                for (size_t m = best.size() - 1; m > k; m--)
                    best[m] = best[m - 1];
                best[k] = ch;
                break;
            }
        }
    }
    for (size_t k = 0; k < best.size(); k++)
        list.rows[main_count + k] = best[k];
    list.set_dirty();
}

void JrxBugSweepView::set_listening(bool on) {
    jrx::log(std::string("bug: listen ") + (on ? "on" : "off"));
    listening_ = on;
    list.hidden(on);
    freq_display.hidden(!on);
    meter.hidden(!on);
    text_big.hidden(!on);
    text_listen_help.hidden(!on);

    if (on) {
        const int ch = list.rows[list.selected];
        if (ch < 0) {
            listening_ = false;
            set_listening(false);
            return;
        }
        tune(ch);
        freq_display.set(channel_frequency(ch));
        audio::output::unmute();
        text_listen_help.set(
            "部屋で話す・音楽を流す。\n"
            "その音が聞こえたら盗聴器です。\n"
            "近づくほどレベルが上がります。\n"
            "（ピーとハウリングすることも）");
    } else {
        audio::output::mute();
        update_rows();
        tune(list.rows[0] >= 0 ? list.rows[0] : 0);
        cycle_pos = 0;
    }
    update_texts();
    set_dirty();
}

void JrxBugSweepView::update_texts() {
    if (listening_) {
        text_status.set("聞いて確認中");
        text_hint.set(std::string(channels[index_].name) + " " + mhz3(channel_frequency(index_)) + "MHz");
        text_help.set("決定:一覧に戻る 上下:音量");
    } else {
        text_status.set("チェック中 " + to_string_dec_uint(cycles_) + "周 基準" + to_string_dec_int(floor_db_) + "dB");
        text_hint.set("赤 = 周りより強い電波があります");
        text_help.set("ダイヤル:選択 決定:聞いて確認");
    }
}

void JrxBugSweepView::on_statistics(const ChannelStatistics& statistics) {
    const int32_t db = statistics.max_db;

    if (listening_) {
        levels[index_] = std::clamp<int32_t>(db, -120, 0);
        meter.set(db, floor_db_ + alert_margin_db, true);
        text_big.set("レベル " + to_string_dec_int(db) + "dB（基準より" +
                     to_string_dec_int(db - floor_db_) + "dB）");
        return;
    }

    if (skip_) {
        skip_--;
        return;
    }
    best_db_ = std::max(best_db_, db);
    if (++samples_ < 1)
        return;
    levels[index_] = std::clamp<int32_t>(best_db_, -120, 0);
    list.set_dirty();
    next_channel();
    if (cycle_pos == 0)
        update_texts();
}

bool JrxBugSweepView::on_key(const KeyEvent key) {
    switch (key) {
        case KeyEvent::Select:
            set_listening(!listening_);
            return true;
        case KeyEvent::Up:
        case KeyEvent::Down:
            if (listening_) {
                int v = receiver_model.normalized_headphone_volume();
                v = std::clamp(v + (key == KeyEvent::Up ? 3 : -3), 0, 99);
                receiver_model.set_normalized_headphone_volume(v);
            } else {
                on_encoder(key == KeyEvent::Up ? -1 : 1);
            }
            return true;
        default:
            return false;
    }
}

bool JrxBugSweepView::on_encoder(const EncoderEvent delta) {
    if (listening_ || delta == 0)
        return true;
    const int n = JrxBugList::visible_rows;
    list.selected = (list.selected + n + (delta > 0 ? 1 : -1)) % n;
    list.set_dirty();
    return true;
}

}  // namespace ui
