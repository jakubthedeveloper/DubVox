#include "audio_port.h"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_rom_sys.h>

#include <atomic>

#include "device/codec_settings.h"
#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t BLOCK_SLOT_COUNT = fx::audio::BLOCK_FRAMES * audio_io::SLOTS;
constexpr size_t BLOCK_BYTES = BLOCK_SLOT_COUNT * sizeof(int16_t);
constexpr uint32_t NO_WAIT_MS = 0;

// The overflow counters: written by one interrupt handler each, so a relaxed load and store is enough (a
// read-modify-write atomic could become a library call under -mdisable-hardware-atomics, which an IRAM handler
// cannot make). Static, so in internal RAM, where the I2S interrupt handlers may touch them.
std::atomic<uint32_t> receiveOverflows{0};
std::atomic<uint32_t> sendOverflows{0};

void IRAM_ATTR countOne(std::atomic<uint32_t>& counter) {
    counter.store(counter.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

// Called in the I2S interrupt when a queue was full and the driver dropped its oldest buffer.
bool IRAM_ATTR onReceiveQueueOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
    countOne(receiveOverflows);
    return false;
}

bool IRAM_ATTR onSendQueueOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
    countOne(sendOverflows);
    return false;
}

i2s_chan_config_t channelConfig() {
    i2s_chan_config_t channels = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channels.dma_desc_num = audio_io::DMA_DESCRIPTORS;
    channels.dma_frame_num = audio_io::DMA_FRAMES;
    // A sent buffer is zeroed, so an underrun sends zeros, not old data.
    channels.auto_clear = true;
    return channels;
}

i2s_std_config_t standardConfig() {
    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(fx::audio::SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg =
            {
                .mclk = static_cast<gpio_num_t>(board::MCLK_PIN),
                .bclk = static_cast<gpio_num_t>(board::BCLK_PIN),
                .ws = static_cast<gpio_num_t>(board::LRCK_PIN),
                .dout = static_cast<gpio_num_t>(board::DATA_OUT_PIN),
                .din = static_cast<gpio_num_t>(board::DATA_IN_PIN),
                .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
            },
    };
    config.clk_cfg.clk_src = I2S_CLK_SRC_APLL;
    config.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    return config;
}

bool registerOverflowCallbacks(i2s_chan_handle_t tx, i2s_chan_handle_t rx) {
    i2s_event_callbacks_t receive = {};
    receive.on_recv_q_ovf = onReceiveQueueOverflow;
    i2s_event_callbacks_t send = {};
    send.on_send_q_ovf = onSendQueueOverflow;
    return i2s_channel_register_event_callback(rx, &receive, nullptr) == ESP_OK &&
           i2s_channel_register_event_callback(tx, &send, nullptr) == ESP_OK;
}

bool moved(esp_err_t result, size_t bytes) { return result == ESP_OK && bytes == BLOCK_BYTES; }
}  // namespace

void switchPowerAmplifierOff() {
    pinMode(board::POWER_AMPLIFIER_PIN, OUTPUT);
    digitalWrite(board::POWER_AMPLIFIER_PIN, LOW);
}

void setClipLed(bool lit) {
    const bool high = lit == board::CLIP_LED_ON_LEVEL;
    digitalWrite(board::CLIP_LED_PIN, high ? HIGH : LOW);
}

void clipLedOff() {
    pinMode(board::CLIP_LED_PIN, OUTPUT);
    setClipLed(false);
}

AudioStart AudioPort::start() {
    if (!startI2s()) return {AudioStart::Result::I2sFailed, 0};
    if (!codecWire_.begin(board::CODEC_SDA_PIN, board::CODEC_SCL_PIN, board::CODEC_I2C_FREQUENCY_HZ)) {
        return {AudioStart::Result::CodecBusFailed, 0};
    }
    uint8_t failedRegister = 0;
    const bool codecStarted = writeCodecSettings(failedRegister);
    // The codec is used only here: ending the bus frees its interrupt, which begin() allocated on this core.
    codecWire_.end();
    if (!codecStarted) return {AudioStart::Result::CodecFailed, failedRegister};
    return {AudioStart::Result::Started, 0};
}

bool AudioPort::startI2s() {
    const i2s_chan_config_t channels = channelConfig();
    if (i2s_new_channel(&channels, &tx_, &rx_) != ESP_OK) return false;
    const i2s_std_config_t config = standardConfig();
    if (i2s_channel_init_std_mode(tx_, &config) != ESP_OK) return false;
    if (i2s_channel_init_std_mode(rx_, &config) != ESP_OK) return false;
    // Callbacks can be registered only while the channels are not enabled.
    if (!registerOverflowCallbacks(tx_, rx_)) return false;
    if (i2s_channel_enable(tx_) != ESP_OK) return false;
    return i2s_channel_enable(rx_) == ESP_OK;
}

bool AudioPort::writeCodecSettings(uint8_t& failedRegister) {
    for (const CodecRegister& setting : codecSettings(SampleBits::Sixteen)) {
        if (!writeAndVerify(setting.address, setting.value)) {
            failedRegister = setting.address;
            return false;
        }
    }
    return true;
}

bool AudioPort::writeAndVerify(uint8_t address, uint8_t value) {
    codecWire_.beginTransmission(board::CODEC_ADDRESS);
    codecWire_.write(address);
    codecWire_.write(value);
    if (codecWire_.endTransmission() != 0) return false;

    codecWire_.beginTransmission(board::CODEC_ADDRESS);
    codecWire_.write(address);
    if (codecWire_.endTransmission(false) != 0) return false;
    if (codecWire_.requestFrom(board::CODEC_ADDRESS, board::CODEC_REGISTER_BYTES) != board::CODEC_REGISTER_BYTES) return false;
    return codecWire_.read() == value;
}

uint32_t AudioPort::drain() {
    int16_t frames[BLOCK_SLOT_COUNT] = {};
    const int16_t silence[BLOCK_SLOT_COUNT] = {};
    size_t bytes = 0;
    uint32_t discarded = 0;
    // 1. The queued input, with the codec's power-up.
    while (discarded < audio_io::DRAIN_BLOCKS_MAX &&
           i2s_channel_read(rx_, frames, BLOCK_BYTES, &bytes, NO_WAIT_MS) == ESP_OK && bytes == BLOCK_BYTES) {
        discarded += 1;
    }
    // 2. Returns just after an RX interrupt; 3. then half a block, away from both interrupts.
    read(frames);
    esp_rom_delay_us(audio_io::ALIGN_WAIT_US);
    // 4. Every free TX buffer filled with zeros, until the queue is empty.
    bool queued = true;
    while (queued) {
        queued = i2s_channel_write(tx_, silence, BLOCK_BYTES, &bytes, NO_WAIT_MS) == ESP_OK && bytes == BLOCK_BYTES;
    }
    return discarded;
}

bool AudioPort::read(int16_t* frames) {
    size_t bytes = 0;
    return moved(i2s_channel_read(rx_, frames, BLOCK_BYTES, &bytes, audio_io::I2S_TIMEOUT_MS), bytes);
}

bool AudioPort::write(const int16_t* frames) {
    size_t bytes = 0;
    return moved(i2s_channel_write(tx_, frames, BLOCK_BYTES, &bytes, audio_io::I2S_TIMEOUT_MS), bytes);
}

uint32_t AudioPort::droppedBuffers() const {
    return receiveOverflows.load(std::memory_order_relaxed) + sendOverflows.load(std::memory_order_relaxed);
}
}  // namespace fx::device
