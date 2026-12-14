#!/usr/bin/env bash
# Builds the host performance check and runs it with the given arguments, from the project root.
#
#   tools/bench.sh [--runs N] [--case NAME]...
set -euo pipefail
cd "$(dirname "$0")/.."
pio run -e bench -s
exec .pio/build/bench/program "$@"
