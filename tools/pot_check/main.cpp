// Hardware check for the panel potentiometers: prints which ADS7830 channel moved.
// Build and flash with: pio run -e pot_check -t upload

#include <Arduino.h>
#include <Wire.h>

namespace {

// Wiring as in RudeBox, tested on this board.
constexpr int SDA_PIN = 23;
constexpr int SCL_PIN = 18;
constexpr uint8_t ADS7830_ADDRESS = 0x48;
constexpr uint32_t I2C_FREQUENCY_HZ = 400000;

constexpr uint32_t SERIAL_BAUD = 115200;
constexpr uint32_t SCAN_PERIOD_MS = 20;
constexpr uint32_t RETRY_PERIOD_MS = 1000;
constexpr uint8_t CHANNEL_COUNT = 8;
constexpr int SAMPLES_PER_READ = 8;
constexpr int FULL_SCALE = 255;
// SPEC.md section 8.
constexpr const char* NAMES[CHANNEL_COUNT] = {"SEND",  "TIME",  "FEEDBACK", "FILTER",
                                              "FOCUS", "SPACE", "-",        "-"};
// A smaller change is taken as noise.
constexpr int MOVE_THRESHOLD = 4;
// Bit n set skips CHn. A channel with no knob on it floats and reports movement on its own.
// CH6 and CH7 have nothing connected at the moment.
constexpr uint8_t SKIPPED_CHANNELS = (1 << 6) | (1 << 7);

struct Channel {
    int reported = 0;
    int lowest = FULL_SCALE;
    int highest = 0;
};

Channel channels[CHANNEL_COUNT];
bool initialized = false;

// Single-ended input, external reference, converter on. The channel select bits are not in
// channel order (ADS7830 datasheet, table 2).
uint8_t commandFor(uint8_t channel) {
    const uint8_t select = ((channel << 2) | (channel >> 1)) & 0x07;
    return 0x84 | (select << 4);
}

bool readOnce(uint8_t channel, uint8_t& value) {
    Wire.beginTransmission(ADS7830_ADDRESS);
    Wire.write(commandFor(channel));
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(ADS7830_ADDRESS, static_cast<uint8_t>(1)) != 1) return false;
    value = Wire.read();
    return true;
}

bool readAveraged(uint8_t channel, int& value) {
    int sum = 0;
    for (int i = 0; i < SAMPLES_PER_READ; ++i) {
        uint8_t sample = 0;
        if (!readOnce(channel, sample)) return false;
        sum += sample;
    }
    value = (sum + SAMPLES_PER_READ / 2) / SAMPLES_PER_READ;
    return true;
}

bool isSkipped(uint8_t channel) { return (SKIPPED_CHANNELS >> channel) & 1; }

int percent(int value) { return (value * 100 + FULL_SCALE / 2) / FULL_SCALE; }

void track(Channel& channel, int value) {
    channel.lowest = min(channel.lowest, value);
    channel.highest = max(channel.highest, value);
}

// The ends are always reported, so the full travel of a knob can be checked.
bool hasMoved(const Channel& channel, int value) {
    if (value == channel.reported) return false;
    if (value == 0 || value == FULL_SCALE) return true;
    return abs(value - channel.reported) >= MOVE_THRESHOLD;
}

void printChannel(uint8_t index, const Channel& channel) {
    Serial.printf("CH%u %-8s %3d%%  (raw %3d, seen %3d..%3d)\n", index, NAMES[index],
                  percent(channel.reported), channel.reported, channel.lowest, channel.highest);
}

bool scan() {
    for (uint8_t index = 0; index < CHANNEL_COUNT; ++index) {
        if (isSkipped(index)) continue;
        int value = 0;
        if (!readAveraged(index, value)) return false;

        Channel& channel = channels[index];
        track(channel, value);
        if (!initialized || hasMoved(channel, value)) {
            channel.reported = value;
            printChannel(index, channel);
        }
    }
    if (!initialized) Serial.println("Turn one knob at a time.");
    initialized = true;
    return true;
}

}  // namespace

void setup() {
    Serial.begin(SERIAL_BAUD);
    Wire.begin(SDA_PIN, SCL_PIN, I2C_FREQUENCY_HZ);
    Serial.println("\nPotentiometer check. Start positions:");
}

void loop() {
    if (!scan()) {
        Serial.printf("No answer from the ADS7830 at 0x%02X (SDA GPIO%d, SCL GPIO%d)\n",
                      ADS7830_ADDRESS, SDA_PIN, SCL_PIN);
        delay(RETRY_PERIOD_MS);
        return;
    }
    delay(SCAN_PERIOD_MS);
}
