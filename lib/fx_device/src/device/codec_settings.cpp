#include "device/codec_settings.h"

namespace fx::device {
namespace {
// The ES8388 setup of RudeBox, tested on this board, with the PGA at 0 dB: the analog board sets the level.
// Microphone bias stays powered down. Only the word length registers (adcFormat 0x0C, dacFormat 0x17) depend on the
// sample width: ADCWL (0x0C bits 4:2) and DACWL (0x17 bits 5:3) are 011 for 16-bit and 000 for 24-bit.
constexpr std::array<CodecRegister, CODEC_SETTINGS_COUNT> settingsFor(uint8_t adcFormat, uint8_t dacFormat) {
    return {{
        {0x19, 0x04},       // DAC muted during setup.
        {0x01, 0x50},       // Analog bias profile.
        {0x02, 0x00},       // Digital core and clocks on.
        {0x08, 0x00},       // Codec is the I2S slave.
        {0x04, 0xC0},       // DAC and analog outputs off.
        {0x00, 0x12},       // Play/record clock profile.
        {0x03, 0xFF},       // ADC off while it is configured.
        {0x09, 0x00},       // PGA gain 0 dB, both sides.
        {0x0A, 0x50},       // LINPUT2/RINPUT2: the board's LINE IN.
        {0x0B, 0x02},       // Stereo ADC, data output on.
        {0x0C, adcFormat},  // ADC standard I2S, word length.
        {0x0D, 0x02},       // ADC MCLK/Fs = 256.
        {0x0E, 0x30},       // ADC high-pass filters on.
        {0x0F, 0x00},       // ADC unmuted.
        {0x10, 0x00},       // Left ADC digital volume 0 dB.
        {0x11, 0x00},       // Right ADC digital volume 0 dB.
        {0x12, 0x00},       // Automatic level control off.
        {0x16, 0x00},       // Noise gate off.
        {0x17, dacFormat},  // DAC standard I2S, word length.
        {0x18, 0x02},       // DAC MCLK/Fs = 256.
        {0x1A, 0x00},       // Left DAC digital volume 0 dB.
        {0x26, 0x00},       // No analog bypass.
        {0x27, 0x90},       // Left DAC to the left output mixer.
        {0x2A, 0x00},       // Nothing to the right output mixer.
        {0x2B, 0x80},       // ADC and DAC share LRCK.
        {0x2E, 0x1E},       // LOUT1 0 dB.
        {0x30, 0x1E},       // LOUT2 0 dB.
        {0x03, 0xA9},       // Right input and ADC on; left off; microphone bias off; low power.
        {0x04, 0x68},       // Left DAC and left outputs on: the analog board takes the left output.
        {0x19, 0x22},       // DAC unmuted, the register's default bits kept: 0x00 pops after digital silence.
    }};
}

constexpr auto SIXTEEN_BIT = settingsFor(0x0C, 0x18);
constexpr auto TWENTY_FOUR_BIT = settingsFor(0x00, 0x00);
}  // namespace

const std::array<CodecRegister, CODEC_SETTINGS_COUNT>& codecSettings(SampleBits bits) {
    return bits == SampleBits::Sixteen ? SIXTEEN_BIT : TWENTY_FOUR_BIT;
}
}  // namespace fx::device
