#pragma once
#include <cstdint>
#include <Wire.h>
#include <driver/i2s_std.h>

#include "device_config.h"

namespace fx::device {
// How the start of the audio port ended.
struct AudioStart {
    enum class Result { Started, I2sFailed, CodecBusFailed, CodecFailed };
    Result result;
    // For CodecFailed: the first register that did not read back (or the one a write failed on).
    uint8_t failedRegister;

    bool ok() const { return result == Result::Started; }
};

// Drives the on-board power amplifier's enable low (off); it stays low.
void switchPowerAmplifierOff();

// I2S full duplex with the ES8388 behind it (block sizes and pins in device_config.h). The firmware owns one.
class AudioPort {
 public:
    // The overflow callbacks are registered and the I2S channels enabled, then every register of
    // codecSettings(Sixteen) is written and read back. I2S comes first: the codec needs MCLK during its setup.
    AudioStart start();

    // Reads and discards what is queued (timeout 0), answering each block with one block of zeros, until there is no
    // data or audio_io::DRAIN_BLOCKS_MAX blocks: the input-to-output offset is then the same on every boot. Returns
    // the number of blocks discarded.
    uint32_t drain();

    // One block of BLOCK_FRAMES stereo frames, with a timeout of I2S_TIMEOUT_MS. False when it failed or moved less
    // than a whole block.
    bool read(int16_t* frames);
    bool write(const int16_t* frames);

    // The buffers the I2S driver dropped on both channels since boot, because the audio task was late. Neither read
    // nor write shows them.
    uint32_t droppedBuffers() const;

 private:
    bool startI2s();
    bool writeCodecSettings(uint8_t& failedRegister);
    bool writeAndVerify(uint8_t address, uint8_t value);

    i2s_chan_handle_t tx_ = nullptr;
    i2s_chan_handle_t rx_ = nullptr;
    TwoWire codecWire_{board::CODEC_I2C_PORT};
};
}  // namespace fx::device
