#!/usr/bin/env bash
# Builds the listening render tool and runs it with the given arguments, from the project root.
#
#   tools/render.sh <scenario file> [--target <name>] [--wav <path>] [--svg <path>]
set -euo pipefail
cd "$(dirname "$0")/.."
pio run -e render -s
exec .pio/build/render/program "$@"
