#pragma once

// Marks a function that runs on the audio path, on either core, per block or per frame: on the ESP32 build of fx_core (FX_HOT_IN_IRAM) it
// is placed in internal instruction RAM, because flash code is evicted from the cache by the PSRAM delay line. The
// section name is unique within a file, as in ESP-IDF's IRAM_ATTR. Put it on the definition in a .cpp, never in a
// header. Elsewhere it is empty.
#ifdef FX_HOT_IN_IRAM
#define FX_HOT_SECTION_NAME_(counter) ".iram1.fx_hot." #counter
#define FX_HOT_SECTION_(counter) __attribute__((section(FX_HOT_SECTION_NAME_(counter))))
#define FX_HOT FX_HOT_SECTION_(__COUNTER__)
#else
#define FX_HOT
#endif
