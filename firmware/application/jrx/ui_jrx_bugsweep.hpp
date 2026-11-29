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

// Bug (hidden transmitter) sweeper for the analog bugs sold in Japan.
//
// 1. Check: the receiver cycles through the well known bug frequencies
//    (盗聴6波 and others) and shows the level of each one.
// 2. Listen: pick a channel that stands out; the receiver stays on it with
//    audio on. Talk or play music in the room: if you hear it, it is a bug.
//    The level rises when you get closer to it.

#ifndef __UI_JRX_BUGSWEEP_H__
#define __UI_JRX_BUGSWEEP_H__

#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "app_settings.hpp"
#include "radio_state.hpp"
#include "receiver_model.hpp"
#include "message.hpp"

#include "ui_jrx_receiver.hpp"

#include <array>

namespace ui {

struct JrxBugChannel {
    uint32_t khz10;  // frequency in 10 Hz units (fits 32 bits up to 42 GHz)
    const char* name;
};

class JrxBugList : public Widget {
   public:
    static constexpr size_t visible_rows = 9;

    JrxBugList(Rect parent_rect);
    JrxBugList(const JrxBugList&) = delete;
    JrxBugList& operator=(const JrxBugList&) = delete;
    void paint(Painter& painter) override;

    // rows: index into the channel table, -1 = empty
    std::array<int16_t, visible_rows> rows{};
    size_t selected{0};
    int16_t current{-1};  // channel being measured now
    const int8_t* levels{nullptr};
    int32_t floor_db{-100};
};

class JrxBugSweepView : public View {
   public:
    JrxBugSweepView(NavigationView& nav);
    ~JrxBugSweepView();

    void set_parent_rect(Rect new_parent_rect) override;
    void focus() override;
    std::string title() const override { return "盗聴器発見"; };

    bool on_key(const KeyEvent key) override;
    bool on_encoder(const EncoderEvent delta) override;

   private:
    NavigationView& nav_;
    RxRadioState radio_state_{ReceiverModel::Mode::NarrowbandFMAudio};
    app_settings::SettingsManager settings_{"rx_jrx_bug", app_settings::Mode::RX};

    bool listening_{false};
    size_t index_{0};      // channel being measured
    uint8_t skip_{0};      // statistics to drop after a retune
    uint8_t samples_{0};   // statistics taken on this channel
    int32_t best_db_{-120};
    uint32_t cycles_{0};
    int32_t floor_db_{-100};

    Text text_status{{UI_POS_X(0), UI_POS_Y(0), UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};
    Text text_hint{{UI_POS_X(0), UI_POS_Y(1), UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};
    JrxBugList list{{0, UI_POS_Y(2) + 4, screen_width, 9 * 18}};
    JrxFrequencyDisplay freq_display{{0, UI_POS_Y(2) + 4, screen_width, 44}};
    JrxSignalMeter meter{{0, UI_POS_Y(2) + 52, screen_width, 22}};
    Text text_big{{UI_POS_X(0), UI_POS_Y(2) + 78, UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};
    Text text_listen_help{{UI_POS_X(0), UI_POS_Y(2) + 100, UI_POS_MAXWIDTH, UI_POS_HEIGHT(4)}, ""};
    Text text_help{{UI_POS_X(0), UI_POS_Y_BOTTOM(2), UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};

    void tune(size_t index);
    void next_channel();
    void update_rows();
    void update_floor();
    void set_listening(bool on);
    void update_texts();
    void on_statistics(const ChannelStatistics& statistics);

    MessageHandlerRegistration message_handler_stats{
        Message::ID::ChannelStatistics,
        [this](const Message* const p) {
            this->on_statistics(static_cast<const ChannelStatisticsMessage*>(p)->statistics);
        }};
};

}  // namespace ui

#endif /*__UI_JRX_BUGSWEEP_H__*/
