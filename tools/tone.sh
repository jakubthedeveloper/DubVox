#!/usr/bin/env bash
# Plays a continuous sine on one USB output of the mixer, for checking the signal path by ear or on the meters.
# Usage: tools/tone.sh [frequency_hz] [level_dbfs] [channel]   (defaults: 1000 Hz, -20 dBFS, channel 1)
# Stop with Ctrl+C.
set -euo pipefail

FREQUENCY_HZ=${1:-1000}
LEVEL_DBFS=${2:--20}
CHANNEL=${3:-1}
DEVICE=hw:ZEDi10
CHANNELS=4
RATE=44100

echo "sine ${FREQUENCY_HZ} Hz, ${LEVEL_DBFS} dBFS peak, USB output ${CHANNEL} of ${DEVICE}; Ctrl+C stops"

python3 -c "
import math, struct, sys
rate, channels, channel = $RATE, $CHANNELS, $CHANNEL - 1
amplitude = 10 ** ($LEVEL_DBFS / 20) * 2147483647
period = rate  # one second of whole cycles for a whole-number frequency
frames = bytearray()
for n in range(period):
    sample = int(amplitude * math.sin(2 * math.pi * $FREQUENCY_HZ * n / rate))
    frames += struct.pack('<' + 'i' * channels, *[sample if c == channel else 0 for c in range(channels)])
out = sys.stdout.buffer
while True:
    out.write(frames)
" | aplay -q -D "$DEVICE" -c "$CHANNELS" -r "$RATE" -f S32_LE -t raw
