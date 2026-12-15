# Platform facts

Facts about the hardware that the design relies on, checked against the datasheets in [README.md](README.md) or against code tested on the hardware. One line per fact, with its source as `<document> p<page>`. Maintained by the `fx-architect` agent; a fact goes in only after it was found in a source, never from memory.

| Fact | Source |
|---|---|
| The ESP32 has 520 KB of internal SRAM. | esp32-datasheet p4 |
| The ESP32 has two cores, each running at up to 240 MHz. | esp32-datasheet p4, p26 |
| The ESP32-A1S module carries 64 Mbit (8 MB) of PSRAM. | esp32-a1s-specification-v2.3 p6 |
| ES8388 register 25 (0x19, DAC Control 3) defaults to 0010 0010 (0x22). RudeBox writes 0x22 there to unmute the DAC without the pop that 0x00 caused. | es8388-datasheet p23 |
| The ADS7830 channel select bits in the command byte are not in channel order; table 2 gives the codes. | ads7830-datasheet p14 |
| External RAM is reached through the cache; up to 8 MB is supported and up to 4 MB is mapped into CPU data memory at a time. | esp32-datasheet p27 |
| GPIO34 to GPIO39 are input-only. | esp32-datasheet p61 |
| On the ES8388, DSDIN (pin 6) is the DAC audio data input and ASDOUT (pin 8) is the ADC audio data output. | es8388-datasheet p6 |
| The module schematic in specification V2.3 wires I2S as MCLK GPIO0, SCLK GPIO5, LRCK GPIO25, DSDIN GPIO26, ADSDOUT GPIO35, and the codec I2C as SCL GPIO23, SDA GPIO18. | esp32-a1s-specification-v2.3 p15 (Figure 6) |
| The board in this box is wired differently from specification V2.3: RudeBox runs on it with BCLK GPIO27 and the codec I2C on SDA GPIO33, SCL GPIO32, and uses GPIO23 and GPIO18 for the ADS7830 bus. MCLK GPIO0, LRCK GPIO25, data out GPIO26 and data in GPIO35 match. For this board the RudeBox pin map is the reference; recheck in stage 0. | RudeBox `src/audio_io.cpp`, `src/es8388.cpp`, `include/app_config.h` (tested on the hardware) |
| RudeBox's hardware-tested firmware is built with pioarduino platform-espressif32 55.3.39 (Arduino-ESP32 3.3.9, ESP-IDF v5.5.4, GCC 14.2). | RudeBox `platformio.ini` (unpinned `espressif32`) plus the strings "3.3.9" and "v5.5.4" in its `.pio/build/esp32dev/firmware.elf` of 2026-11-03 |
| On the ESP32, `float` arithmetic runs on the FPU and `double` arithmetic is a software call (a `double` multiply compiles to a call to `__muldf3`, a `float` multiply to `mul.s`). | esp32-datasheet p26 (FPU); output of xtensa-esp32-elf-g++ 8.4.0 and 14.2.0 |
| The ES8388 ADC reaches full scale at AVDD/3.3 Vrms, and its analog input impedance is 20 kΩ typical. | es8388-datasheet p31 |
| The ES8388 input voltage must stay between DGND − 0.3 V and DVDD + 0.3 V (absolute maximum rating). | es8388-datasheet p30 |
| On the Audio Kit V2.2 the LINE IN jack J1 reaches the module pins LINEINL and LINEINR through series capacitors C12 and C13; their values are not shown. | esp32-audio-kit-v2.2-schematic p2 |
| Arduino-ESP32 3.3.9 (the `esp32dev` environment) builds with `-Os` (`CONFIG_COMPILER_OPTIMIZATION_SIZE=y`). | framework-arduinoespressif32-libs/esp32/sdkconfig line 570; pioarduino builder flags |
| The ADS7830 converts up to 10 kSPS in I2C Fast mode (400 kHz). One read in F/S mode is write-address byte, command byte, repeated START, read-address byte, data byte (Figure 15), about 40 SCL cycles, so one scan of 8 single reads is about 0.8 ms on the bus, and 8 reads per channel about 6.4 ms before driver overhead. | ads7830-datasheet p3, p15 |
| Each of the two CPUs has its own 32 KB cache for external memory (flash, PSRAM); internal SRAM is reached directly by both CPUs at the same addresses. | esp32-technical-reference-manual p63, p66, p71 |
| With the `esp32dev` toolchain (xtensa-esp32-elf-g++ 14.2.0, `-Os`), `std::atomic<uint32_t>`, `std::atomic<uint8_t>` and `std::atomic<bool>` are always lock-free. A 32-bit `exchange` compiles to an S32C1I compare-and-swap loop between `memw` barriers; a `bool` `exchange` is a compare-and-swap on the 32-bit word that contains it. | compiler output, 2026-12-16 |
