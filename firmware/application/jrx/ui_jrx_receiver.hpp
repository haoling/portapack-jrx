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

// JRX main receiver screen: a handheld scanner style UI (IC-R6 / DJ-X100 like).
//
//   Dial (encoder)  : frequency (VFO) / channel (MEM)
//   Up / Down       : volume
//   Left / Right    : choose a function key at the bottom
//   Select          : use the function key
//   Touch           : frequency -> direct entry, function keys, waterfall

#ifndef __UI_JRX_RECEIVER_H__
#define __UI_JRX_RECEIVER_H__

#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "ui_menu.hpp"
#include "ui_receiver.hpp"
#include "ui_spectrum.hpp"
#include "theme.hpp"
#include "app_settings.hpp"
#include "radio_state.hpp"
#include "receiver_model.hpp"
#include "freqman_db.hpp"
#include "message.hpp"

#include "jrx_bands.hpp"

#include <array>
#include <string>
#include <vector>

namespace ui {

/* Seven segment style frequency display: "MMMM.kkk" big, then 2 small
 * digits (10 Hz) for 6.25 kHz channels. */
class JrxFrequencyDisplay : public Widget {
   public:
    std::function<void()> on_touch_select{};

    JrxFrequencyDisplay(Rect parent_rect);
    void set(rf::Frequency f);
    void set_color(Color c);
    void paint(Painter& painter) override;
    bool on_touch(const TouchEvent event) override;

   private:
    rf::Frequency frequency_{0};
    Color color_{Color::white()};
    void draw_digit(Painter& painter, Point p, int digit, int w, int h, int t, Color c);
};

/* Bar type signal meter with S / dB scale and squelch marker. */
class JrxSignalMeter : public Widget {
   public:
    JrxSignalMeter(Rect parent_rect);
    void set(int32_t db, int32_t squelch_db, bool open);
    void paint(Painter& painter) override;

   private:
    int32_t db_{-120};
    int32_t squelch_db_{-80};
    bool open_{false};
    int32_t peak_db_{-120};
    uint8_t peak_hold_{0};
};

/* Function key bar: 2 rows x 4 keys, one is highlighted. */
class JrxFunctionKeys : public Widget {
   public:
    static constexpr size_t key_count = 8;
    std::function<void(size_t)> on_touch_key{};

    JrxFunctionKeys(Rect parent_rect);
    void set_label(size_t index, const std::string& label);
    void set_cursor(size_t index, bool editing);
    void paint(Painter& painter) override;
    bool on_touch(const TouchEvent event) override;

   private:
    std::array<std::string, key_count> labels_{};
    size_t cursor_{0};
    bool editing_{false};
};

class JrxReceiverView : public View {
   public:
    JrxReceiverView(NavigationView& nav);
    ~JrxReceiverView();

    void set_parent_rect(Rect new_parent_rect) override;
    void focus() override;
    std::string title() const override { return "JRX 受信機"; };

    bool on_key(const KeyEvent key) override;
    bool on_encoder(const EncoderEvent delta) override;

   private:
    enum Key : size_t {
        KEY_VFO_MEM = 0,
        KEY_BAND,
        KEY_MODE,
        KEY_STEP,
        KEY_SQL,
        KEY_SCAN,
        KEY_GAIN,
        KEY_MEMORY,
    };

    enum class ScanState : uint8_t {
        Off,
        Moving,    // retuned, waiting for fresh statistics
        Sampling,  // evaluating the channel
        Holding,   // stopped on a signal
    };

    NavigationView& nav_;
    RxRadioState radio_state_{ReceiverModel::Mode::AMAudio};

    // Persistent settings
    uint32_t band_index_{1};
    uint32_t demod_index_{0};
    uint32_t step_hz_{25000};
    int32_t squelch_db_{-80};
    uint32_t gain_level_{3};
    bool memory_mode_{false};
    uint32_t memory_index_{0};
    std::string memory_file_{"JRX_AIR"};

    app_settings::SettingsManager settings_{
        "rx_jrx",
        app_settings::Mode::RX,
        {
            {"band"sv, &band_index_},
            {"demod"sv, &demod_index_},
            {"step"sv, &step_hz_},
            {"squelch_db"sv, &squelch_db_},
            {"gain_level"sv, &gain_level_},
            {"memory_mode"sv, &memory_mode_},
            {"memory_index"sv, &memory_index_},
            {"memory_file"sv, &memory_file_},
        }};

    // State
    size_t cursor_{KEY_BAND};
    bool editing_{false};
    ScanState scan_{ScanState::Off};
    int8_t scan_dir_{1};
    uint32_t hold_ticks_{0};
    bool squelch_open_{false};
    uint8_t squelch_hang_{0};
    int32_t last_db_{-120};
    freqman_db memory_{};
    std::vector<uint32_t> logged_{};  // found frequencies already written (kHz*10)

    // Widgets
    Text text_band{{UI_POS_X(0), UI_POS_Y(0), UI_POS_WIDTH(20), UI_POS_HEIGHT(1)}, ""};
    Text text_mode{{UI_POS_X_RIGHT(9), UI_POS_Y(0), UI_POS_WIDTH(9), UI_POS_HEIGHT(1)}, ""};
    JrxFrequencyDisplay freq_display{{0, UI_POS_Y(1), screen_width, 44}};
    Text text_channel{{UI_POS_X(0), UI_POS_Y(1) + 46, UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};
    JrxSignalMeter meter{{0, UI_POS_Y(2) + 48, screen_width, 22}};
    Text text_status{{UI_POS_X(0), UI_POS_Y(2) + 72, UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};
    JrxFunctionKeys keys{{0, UI_POS_Y(3) + 74, screen_width, 40}};
    Text text_help{{UI_POS_X(0), UI_POS_Y(3) + 116, UI_POS_MAXWIDTH, UI_POS_HEIGHT(1)}, ""};

    spectrum::WaterfallView waterfall{true};
    static constexpr Dim header_height = UI_POS_Y(3) + 134;

    // Radio
    void start_demod();
    void apply_demod();
    void apply_gain();
    void set_frequency(rf::Frequency f);
    void tune_steps(int32_t steps);
    rf::Frequency snap_to_band(rf::Frequency f) const;
    const jrx::Band& band() const { return jrx::bands[band_index_ < jrx::band_count ? band_index_ : 0]; }
    void select_band(size_t index);

    // Memory
    void load_memory_file();
    void select_memory(size_t index);
    void memory_menu();
    void store_current_frequency();
    void log_found_frequency(rf::Frequency f);

    // Scan
    void scan_start();
    void scan_stop();
    void scan_next();
    void on_statistics(const ChannelStatistics& statistics);

    // UI
    void activate_key(size_t index);
    void edit_value(int32_t delta);
    void update_all();
    void update_labels();
    void update_status();
    void update_help();

    MessageHandlerRegistration message_handler_stats{
        Message::ID::ChannelStatistics,
        [this](const Message* const p) {
            this->on_statistics(static_cast<const ChannelStatisticsMessage*>(p)->statistics);
        }};
};

/* Simple list view (band list, memory list ...). */
class JrxListView : public View {
   public:
    JrxListView(NavigationView& nav, const std::string& title);
    void add_item(const std::string& text, Color color, std::function<void()> action);
    void set_highlighted(size_t index) { menu_view.set_highlighted(index); }
    void focus() override;
    std::string title() const override { return title_; };

   private:
    NavigationView& nav_;
    std::string title_;
    MenuView menu_view{};
};

}  // namespace ui

#endif /*__UI_JRX_RECEIVER_H__*/
