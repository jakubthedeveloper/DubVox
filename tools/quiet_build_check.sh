#!/usr/bin/env bash
# Checks that the quiet firmware (env esp32dev_quiet, -DFX_NO_SERIAL) carries none of the box's serial messages, and
# that the normal firmware does carry them, so the check cannot pass on a renamed message. Run both builds first.
set -uo pipefail
cd "$(dirname "$0")/.."

MESSAGES=("ready delay_ms=" "level wet=" "error codec" "tasks audio_stack_free=")
status=0

for message in "${MESSAGES[@]}"; do
    if ! grep -qaF "$message" .pio/build/esp32dev/firmware.bin; then
        echo "quiet build check: FAIL - \"$message\" is missing from the normal firmware: update this script"
        status=1
    fi
    if grep -qaF "$message" .pio/build/esp32dev_quiet/firmware.bin; then
        echo "quiet build check: FAIL - the quiet firmware holds \"$message\""
        status=1
    fi
done

[[ $status == 0 ]] && echo "quiet build check: no serial messages in the quiet firmware"
exit "$status"
