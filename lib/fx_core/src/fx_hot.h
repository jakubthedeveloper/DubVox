#pragma once

// Marks a function of the core that runs on the audio core once per block or once per frame. On the ESP32 build of
// fx_core (FX_HOT_IN_IRAM) it is placed in internal instruction RAM: flash code and the PSRAM delay line share one
// 32 KB cache, and the delay line's accesses evicted the code (tasks/D03a: slowest block 121 % of the deadline from
// flash, 63 % from IRAM). The name is unique within a file, as in ESP-IDF's IRAM_ATTR, so two functions never share
// a section. Put it on the definition in a .cpp, never in a header. Elsewhere it is empty.
#ifdef FX_HOT_IN_IRAM
#define FX_HOT_SECTION_NAME_(counter) ".iram1.fx_hot." #counter
#define FX_HOT_SECTION_(counter) __attribute__((section(FX_HOT_SECTION_NAME_(counter))))
#define FX_HOT FX_HOT_SECTION_(__COUNTER__)
#else
#define FX_HOT
#endif
