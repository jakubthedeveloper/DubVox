#!/usr/bin/env bash
# Runs every check of the project and prints a short summary, from any folder:
#
#   tools/check.sh            no hardware headers in the core and device logic, native tests, pending panel tests, the render, bench, esp32dev (normal and quiet), pot_check and device bench builds, the hot code and quiet build checks
#   tools/check.sh --bench    the same, then one run of the host performance check
#   tools/check.sh --native   only the native tests (quick check during a task)
#
# Full output of each step goes to .pio/check-logs/<step>.log; the summary names the log of each failed step.
# The pending tests (FX_PENDING_UNTIL) are expected to fail until their task is built: their failures are listed,
# not counted as a failed check. Exit status: 0 when native and every build pass, 1 otherwise.
set -uo pipefail
cd "$(dirname "$0")/.."

mode=all
case "${1:-}" in
    "") ;;
    --bench) mode=bench ;;
    --native) mode=native ;;
    *) echo "usage: tools/check.sh [--bench | --native]" >&2; exit 2 ;;
esac

logs=.pio/check-logs
mkdir -p "$logs"
status=0

# The pio summary line ("N test cases: X failed, Y succeeded") and the failing tests with their messages.
testSummary() {
    local log="$1"
    local summary
    summary="$(grep -E "test cases:" "$log" | tail -1 | sed -E 's/=+//g; s/^ +| +$//g')"
    echo "${summary:-no test summary (see $log)}"
    grep -E "\[FAILED\]" "$log" | sed -E 's/\t\[FAILED\]$//; s/^/  FAILED /' | head -40
}

runTests() {
    local name="$1"; shift
    if pio test "$@" >"$logs/$name.log" 2>&1; then
        echo "$name: $(testSummary "$logs/$name.log" | head -1)"
        return 0
    fi
    echo "$name: FAILED - $(testSummary "$logs/$name.log")"
    echo "  log: $logs/$name.log"
    return 1
}

runBuild() {
    local env="$1"
    if pio run -e "$env" -s >"$logs/build-$env.log" 2>&1; then
        echo "build $env: ok"
        return 0
    fi
    echo "build $env: FAILED"
    grep -E "error|Error" "$logs/build-$env.log" | head -10 | sed 's/^/  /'
    echo "  log: $logs/build-$env.log"
    return 1
}

# The core and the device logic are hardware-free: a hardware header there fails the check, with file and line.
runHardwareHeaderCheck() {
    local found
    found="$(grep -rnE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"](Arduino\.h|Wire\.h|esp_[^>"]*|freertos/[^>"]*|driver/[^>"]*|soc/[^>"]*)[>"]' \
        lib/fx_core lib/fx_device 2>/dev/null)"
    if [[ -z "$found" ]]; then
        echo "hardware headers in lib/fx_core and lib/fx_device: none"
        return 0
    fi
    echo "hardware headers in lib/fx_core and lib/fx_device: FOUND"
    echo "$found" | sed 's/^/  /'
    return 1
}

runHardwareHeaderCheck || status=1
runTests native -e native || status=1
[[ "$mode" == native ]] && exit "$status"

# Expected failures: report, but do not fail the check.
if pio test -e pending -f test_panel >"$logs/pending.log" 2>&1; then
    echo "pending: $(testSummary "$logs/pending.log" | head -1) (no pending marks fail)"
else
    echo "pending (failures expected while FX_PENDING_UNTIL marks are left): $(testSummary "$logs/pending.log")"
fi

for env in render bench esp32dev esp32dev_quiet pot_check device_bench; do
    runBuild "$env" || status=1
done

# The core's per-block and per-frame code must be in IRAM in the firmware as built (tools/hot_code_check.sh).
runHotCodeCheck() {
    if tools/hot_code_check.sh >"$logs/hot-code.log" 2>&1; then
        grep -E "^hot code check: \.pio|fx:: functions in IRAM" "$logs/hot-code.log" | sed 's/^hot code check: .pio\/build\/\([a-z_0-9]*\)\/.*/hot code check \1:/; s/^ */  /'
        return 0
    fi
    echo "hot code check: FAILED"
    grep -E "FAIL" "$logs/hot-code.log" | head -10
    echo "  log: $logs/hot-code.log"
    return 1
}
runHotCodeCheck || status=1

# The quiet firmware carries no serial messages (tools/quiet_build_check.sh).
tools/quiet_build_check.sh || status=1

if [[ "$mode" == bench ]]; then
    if .pio/build/bench/program --runs 1 >"$logs/bench.log" 2>&1; then
        echo "bench:"
        sed 's/^/  /' "$logs/bench.log" | tail -15
    else
        echo "bench: FAILED"; echo "  log: $logs/bench.log"; status=1
    fi
fi

exit "$status"
