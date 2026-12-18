#pragma once
#include <cstddef>

#include "device/input_meter.h"

namespace fx::device {
// The status line the console prints, without the newline: key=value pairs as tools/codec_check.py reads them, levels
// in dBFS with one decimal (-120.0 for silence). Returns the length written; the text is cut to fit `capacity`.
size_t formatStatusLine(const LevelReport& report, bool wet, char* out, size_t capacity);
}  // namespace fx::device
