// Hardware check for the codec path (SPEC section 10, stage 2): LINE IN (right) goes to the codec
// output unchanged except for a fixed delay, so in a recording of the box output the wet copy
// stands apart from the dry path. tools/codec_check.py plays the test signals and measures.
// Build and flash with: pio run -e codec_check -t upload
//
// Serial commands, 115200 baud, one per line, as the box firmware's (device/console_command.h):
//   wet on   the default         wet off  the codec output plays zeros
//   status   print the status line now
// Every REPORT_PERIOD_MS the firmware prints one line:
//   level wet=1 delay_ms=250 in_peak=-20.1 in_rms=-23.2 other_peak=-90.3 clipped=0 errors=0
// Levels are dBFS over the period; other_peak is the input slot that is not used, as a check
// that the right slot was chosen. clipped counts input samples at full scale.

#include <Arduino.h>
#include <Wire.h>
#include <driver/i2s_std.h>
#include <math.h>

#include "device/console_command.h"

namespace {

// ---- Configuration

constexpr uint32_t SERIAL_BAUD = 115200;
constexpr uint32_t SAMPLE_RATE_HZ = 44100;  // FX_CORE_PLAN section 8.2
constexpr uint32_t DELAY_MS = 250;
constexpr uint32_t DELAY_FRAMES = SAMPLE_RATE_HZ * DELAY_MS / 1000;
constexpr uint32_t REPORT_PERIOD_MS = 500;
constexpr size_t BLOCK_FRAMES = 128;

// Pins of this board (docs/platform/FACTS.md, RudeBox tested on the hardware).
constexpr int MCLK_PIN = 0;
constexpr int BCLK_PIN = 27;
constexpr int LRCK_PIN = 25;
constexpr int DATA_OUT_PIN = 26;
constexpr int DATA_IN_PIN = 35;
constexpr int CODEC_SDA_PIN = 33;
constexpr int CODEC_SCL_PIN = 32;
constexpr uint32_t CODEC_I2C_FREQUENCY_HZ = 400000;
constexpr uint8_t CODEC_ADDRESS = 0x10;
// The on-board power amplifier stays off (FX_CORE_PLAN section 8.2).
constexpr int POWER_AMPLIFIER_PIN = 21;

// LINE IN right, RINPUT2 (docs/analog/README.md). Slot 1 of each frame, as RudeBox reads it.
constexpr size_t INPUT_SLOT = 1;
constexpr size_t OTHER_SLOT = 1 - INPUT_SLOT;
constexpr size_t SLOTS = 2;

// ---- Codec

struct Setting {
    uint8_t reg;
    uint8_t value;
};

// RudeBox's ES8388 setup (tested on this board) with the PGA at 0 dB: the analog board sets the
// level. Microphone bias stays powered down.
constexpr Setting CODEC_SETTINGS[] = {
    {0x19, 0x04},  // DAC muted during setup.
    {0x01, 0x50},  // Analog bias profile.
    {0x02, 0x00},  // Digital core and clocks on.
    {0x08, 0x00},  // Codec is the I2S slave.
    {0x04, 0xC0},  // DAC and analog outputs off.
    {0x00, 0x12},  // Play/record clock profile.
    {0x03, 0xFF},  // ADC off while it is configured.
    {0x09, 0x00},  // PGA gain 0 dB, both sides.
    {0x0A, 0x50},  // LINPUT2/RINPUT2: board LINE IN.
    {0x0B, 0x02},  // Stereo ADC, data output on.
    {0x0C, 0x0C},  // ADC standard I2S, 16-bit.
    {0x0D, 0x02},  // ADC MCLK/Fs = 256.
    {0x0E, 0x30},  // ADC high-pass filters on.
    {0x0F, 0x00},  // ADC unmuted.
    {0x10, 0x00},  // Left ADC digital volume 0 dB.
    {0x11, 0x00},  // Right ADC digital volume 0 dB.
    {0x12, 0x00},  // Automatic level control off.
    {0x16, 0x00},  // Noise gate off.
    {0x17, 0x18},  // DAC standard I2S, 16-bit.
    {0x18, 0x02},  // DAC MCLK/Fs = 256.
    {0x1A, 0x00},  // Left DAC digital volume 0 dB.
    {0x26, 0x00},  // No analog bypass.
    {0x27, 0x90},  // Left DAC to the left output mixer.
    {0x2A, 0x00},  // Nothing to the right output mixer.
    {0x2B, 0x80},  // ADC and DAC share LRCK.
    {0x2E, 0x1E},  // LOUT1 0 dB.
    {0x30, 0x1E},  // LOUT2 0 dB.
    {0x03, 0xA9},  // Right input and ADC on; left off; mic bias off; low power.
    // Left DAC and left outputs on. With the right side on as well the box output did not change
    // (2026-12-18): the analog board takes the left output.
    {0x04, 0x68},
    {0x19, 0x22},  // DAC unmuted, default bits kept: no pop after digital silence (FACTS.md).
};

TwoWire codecWire(1);

bool writeAndVerify(uint8_t reg, uint8_t value) {
    codecWire.beginTransmission(CODEC_ADDRESS);
    codecWire.write(reg);
    codecWire.write(value);
    if (codecWire.endTransmission() != 0) return false;

    codecWire.beginTransmission(CODEC_ADDRESS);
    codecWire.write(reg);
    if (codecWire.endTransmission(false) != 0) return false;
    if (codecWire.requestFrom(CODEC_ADDRESS, static_cast<uint8_t>(1)) != 1) return false;
    return codecWire.read() == value;
}

bool startCodec() {
    if (!codecWire.begin(CODEC_SDA_PIN, CODEC_SCL_PIN, CODEC_I2C_FREQUENCY_HZ)) return false;
    for (const Setting& setting : CODEC_SETTINGS) {
        if (!writeAndVerify(setting.reg, setting.value)) {
            Serial.printf("Codec register 0x%02X did not take 0x%02X\n", setting.reg, setting.value);
            return false;
        }
    }
    return true;
}

// ---- I2S

i2s_chan_handle_t txChannel = nullptr;
i2s_chan_handle_t rxChannel = nullptr;

bool startI2s() {
    i2s_chan_config_t channels = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channels.dma_desc_num = 8;
    channels.dma_frame_num = 256;  // About 46 ms of buffering: room for the serial prints.
    channels.auto_clear = true;
    if (i2s_new_channel(&channels, &txChannel, &rxChannel) != ESP_OK) return false;

    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg =
            {
                .mclk = static_cast<gpio_num_t>(MCLK_PIN),
                .bclk = static_cast<gpio_num_t>(BCLK_PIN),
                .ws = static_cast<gpio_num_t>(LRCK_PIN),
                .dout = static_cast<gpio_num_t>(DATA_OUT_PIN),
                .din = static_cast<gpio_num_t>(DATA_IN_PIN),
                .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
            },
    };
    config.clk_cfg.clk_src = I2S_CLK_SRC_APLL;
    config.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;

    if (i2s_channel_init_std_mode(txChannel, &config) != ESP_OK) return false;
    if (i2s_channel_init_std_mode(rxChannel, &config) != ESP_OK) return false;
    if (i2s_channel_enable(txChannel) != ESP_OK) return false;
    return i2s_channel_enable(rxChannel) == ESP_OK;
}

// ---- Signal path and meters

int16_t inputFrames[BLOCK_FRAMES * SLOTS];
int16_t outputFrames[BLOCK_FRAMES * SLOTS];
int16_t delayLine[DELAY_FRAMES];
size_t delayPosition = 0;
bool wetOn = true;

struct Meter {
    int32_t inputPeak = 0;
    int32_t otherPeak = 0;
    double inputSquares = 0.0;
    uint32_t frames = 0;
    uint32_t clipped = 0;
};

Meter meter;
uint32_t errors = 0;
uint32_t lastReportMs = 0;

void measure(int16_t input, int16_t other) {
    const int32_t magnitude = abs(static_cast<int32_t>(input));
    meter.inputPeak = max(meter.inputPeak, magnitude);
    meter.otherPeak = max(meter.otherPeak, abs(static_cast<int32_t>(other)));
    meter.inputSquares += static_cast<double>(input) * input;
    meter.frames += 1;
    if (magnitude >= 32767) meter.clipped += 1;
}

// One frame through the fixed delay. Both output slots get the sample; only the left DAC is on.
int16_t delayed(int16_t input) {
    const int16_t output = delayLine[delayPosition];
    delayLine[delayPosition] = input;
    delayPosition = (delayPosition + 1) % DELAY_FRAMES;
    return output;
}

void processBlock() {
    size_t bytesRead = 0;
    if (i2s_channel_read(rxChannel, inputFrames, sizeof(inputFrames), &bytesRead, pdMS_TO_TICKS(100)) != ESP_OK ||
        bytesRead != sizeof(inputFrames)) {
        errors += 1;
        return;
    }
    for (size_t frame = 0; frame < BLOCK_FRAMES; ++frame) {
        const int16_t input = inputFrames[frame * SLOTS + INPUT_SLOT];
        measure(input, inputFrames[frame * SLOTS + OTHER_SLOT]);
        const int16_t output = delayed(input);
        outputFrames[frame * SLOTS] = wetOn ? output : 0;
        outputFrames[frame * SLOTS + 1] = wetOn ? output : 0;
    }
    size_t bytesWritten = 0;
    if (i2s_channel_write(txChannel, outputFrames, sizeof(outputFrames), &bytesWritten, pdMS_TO_TICKS(100)) !=
            ESP_OK ||
        bytesWritten != sizeof(outputFrames)) {
        errors += 1;
    }
}

float dbfs(double value) { return value > 0.0 ? 20.0f * log10f(static_cast<float>(value / 32768.0)) : -120.0f; }

void report() {
    const double rms = meter.frames > 0 ? sqrt(meter.inputSquares / meter.frames) : 0.0;
    Serial.printf("level wet=%d delay_ms=%u in_peak=%.1f in_rms=%.1f other_peak=%.1f clipped=%u errors=%u\n",
                  wetOn ? 1 : 0, static_cast<unsigned>(DELAY_MS), dbfs(meter.inputPeak), dbfs(rms),
                  dbfs(meter.otherPeak), static_cast<unsigned>(meter.clipped), static_cast<unsigned>(errors));
    meter = Meter{};
}

fx::device::ConsoleCommandReader commands;

void handleCommands() {
    using Command = fx::device::ConsoleCommand;
    while (Serial.available() > 0) {
        const Command command = commands.take(Serial.read());
        if (command == Command::WetOn) wetOn = true;
        if (command == Command::WetOff) wetOn = false;
        if (command == Command::WetOn || command == Command::WetOff || command == Command::Status) report();
    }
}

void halt(const char* reason) {
    Serial.printf("error %s\n", reason);
    while (true) delay(1000);
}

}  // namespace

void setup() {
    Serial.begin(SERIAL_BAUD);
    pinMode(POWER_AMPLIFIER_PIN, OUTPUT);
    digitalWrite(POWER_AMPLIFIER_PIN, LOW);
    Serial.println("\nCodec check");
    // The codec needs MCLK during its setup (FX_CORE_PLAN section 8.2).
    if (!startI2s()) halt("I2S did not start");
    if (!startCodec()) halt("no answer from the ES8388");
    Serial.printf("ready delay_ms=%u sample_rate=%u\n", static_cast<unsigned>(DELAY_MS),
                  static_cast<unsigned>(SAMPLE_RATE_HZ));
    lastReportMs = millis();
}

void loop() {
    processBlock();
    handleCommands();
    if (millis() - lastReportMs >= REPORT_PERIOD_MS) {
        lastReportMs = millis();
        report();
    }
}
