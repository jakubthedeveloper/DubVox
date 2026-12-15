#!/usr/bin/env bash
# Renders one scenario through every tape character candidate (T9c), to compare them by ear, from the project root:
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

# The listening targets of lib/fx_test_support/src/target_names.h: the configured box, no character, then one
# candidate changed each.
targets=(
    box
    box-plain
    box-wow-strong
    box-hiss-head
    box-hiss-loop
    box-sat-cubic
    box-sat-tanh
    box-dark-4500
    box-dark-3500
)

pio run -e render -s
for target in "${targets[@]}"; do
    .pio/build/render/program "$scenario" --target "$target" --wav "renders/$name/$target.wav" \
        --svg "renders/$name/$target.svg"
done
