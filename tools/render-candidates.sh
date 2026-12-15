#!/usr/bin/env bash
# Renders one scenario through the box with its tape character (box) and without it (box-plain), to hear what the
# character does, and through the box read with each interpolation (box-linear, box-hermite), to choose one, from the
# project root. box-plain has the configured loop low-pass corner too (not the T9b 6000 Hz), so box and box-plain differ
# only in the wobble and the saturation; box equals the box-linear or box-hermite of DELAY_INTERPOLATION:
#
#   tools/render-candidates.sh <scenario file>
#
# It writes renders/<scenario name>/<target>.wav and .svg for each target below (renders/ is git-ignored).
set -euo pipefail
if [[ $# -ne 1 ]]; then
    echo "usage: tools/render-candidates.sh <scenario file>" >&2
    exit 1
fi
scenario="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
name="$(basename "$scenario" .scenario)"
cd "$(dirname "$0")/.."

# The listening targets of lib/fx_test_support/src/target_names.h: the configured box, no character, then the
# configured box with the linear and with the cubic Hermite interpolation.
targets=(
    box
    box-plain
    box-linear
    box-hermite
)

pio run -e render -s
for target in "${targets[@]}"; do
    .pio/build/render/program "$scenario" --target "$target" --wav "renders/$name/$target.wav" \
        --svg "renders/$name/$target.svg"
done
