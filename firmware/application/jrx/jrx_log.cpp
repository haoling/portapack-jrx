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

#include "jrx_log.hpp"

#include "debug.hpp"
#include "file.hpp"
#include "rtc_time.hpp"
#include "sd_card.hpp"
#include "string_format.hpp"

namespace jrx {

namespace {
constexpr File::Size max_log_size = 64 * 1024;
bool started = false;
}  // namespace

void log(const std::string& message) {
    if (sd_card::status() != sd_card::Status::Mounted)
        return;

    static File file{};  // static: File is large, keep it off the stack
    ensure_directory(u"/DEBUG");
    if (!started) {
        // New log on every boot, keep the previous one.
        delete_file(u"/DEBUG/JRX_LOG_PREV.TXT");
        rename_file(u"/DEBUG/JRX_LOG.TXT", u"/DEBUG/JRX_LOG_PREV.TXT");
        started = true;
    }
    if (file.append(u"/DEBUG/JRX_LOG.TXT").is_valid())
        return;
    if (file.size() > max_log_size) {
        file.close();
        if (file.create(u"/DEBUG/JRX_LOG.TXT").is_valid())
            return;
    }
    file.seek(file.size());

    rtc::RTC datetime;
    rtc_time::now(datetime);
    const std::string line =
        to_string_dec_uint(datetime.hour(), 2, '0') + ":" +
        to_string_dec_uint(datetime.minute(), 2, '0') + ":" +
        to_string_dec_uint(datetime.second(), 2, '0') +
        " stack=" + to_string_dec_uint(get_free_stack_space() * 4) +
        " " + message + "\r\n";
    file.write(line.data(), line.size());
    file.close();
}

}  // namespace jrx
