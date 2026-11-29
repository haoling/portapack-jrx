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

// Trace log for debugging on the device: appends one line per event to
// DEBUG/JRX_LOG.TXT on the SD card. The file is closed after every line so
// the last lines survive a crash or reset.

#ifndef __JRX_LOG_H__
#define __JRX_LOG_H__

#include <string>

namespace jrx {

void log(const std::string& message);

}  // namespace jrx

#endif /*__JRX_LOG_H__*/
