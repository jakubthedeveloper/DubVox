#!/usr/bin/env bash
# Checks that the FX core's per-block and per-frame code is in the ESP32's internal instruction RAM (IRAM), not in
# flash (tasks/D03a: from flash the PSRAM delay line evicts it from the shared cache). Run by tools/check.sh after the
# builds; alone: tools/hot_code_check.sh [firmware.elf ...] (default: esp32dev and device_bench).
#
# It lists the function symbols of the firmware, strips the suffixes LTO adds to internal copies ($constprop$0, ...),
# demangles them, and takes every function of fx::panel, fx::effects and fx::dsp, plus PanelInbox::latest and
# reportClip. One counts as in IRAM only when its address is in 0x4008_0000-0x4009_FFFF. Anything else fails, unless it
# is in the allow-list below (setup-time code). It also fails when nothing is found in IRAM, when a named function (two
# everywhere, three more in the box firmware) is not in IRAM, or when an IRAM function of the core calls a flash function
# of the core directly.
# Information only: the flash functions outside fx:: that the core's IRAM code calls (a lead for D03b and D08).
set -uo pipefail
cd "$(dirname "$0")/.."

IRAM_FIRST=40080000
IRAM_LAST=4009ffff

toolchain="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/toolchain-xtensa-esp-elf/bin"
for tool in xtensa-esp32-elf-nm xtensa-esp32-elf-objdump xtensa-esp32-elf-c++filt; do
    if [[ ! -x "$toolchain/$tool" ]]; then
        echo "hot code check: $toolchain/$tool not found (needs toolchain-xtensa-esp-elf, GCC 14; build an ESP32 environment first)" >&2
        exit 2
    fi
done
nm="$toolchain/xtensa-esp32-elf-nm"
objdump="$toolchain/xtensa-esp32-elf-objdump"
cppfilt="$toolchain/xtensa-esp32-elf-c++filt"

# Functions of the core allowed to stay in flash: a regular expression on the demangled name, ` ## `, and why. None of them is
# called from DubVoxBox::setPanel or process: the script fails on a direct call from IRAM into flash.
allowList=(
    # Constructors run once, when the box is built.
    '^fx::[a-zA-Z_:]*::([A-Za-z]+)(<[^>]*>)?::\1\( ## constructor, runs once when the box is built'
    '^fx::[a-zA-Z_:]*::([A-Za-z]+)::\1\( ## constructor, runs once when the box is built'
    # Setup of a filter, oscillator, smoother or tape character; each runs from constructors only.
    '^fx::dsp::Allpass::setGain\( ## called from the plate reverb constructor only'
    '^fx::dsp::OnePoleHighpass::setCornerHz\( ## called from constructors only'
    '^fx::dsp::OnePoleLowpass::setCornerHz\( ## called from constructors only'
    '^fx::dsp::\(anonymous namespace\)::cornerKeptInRange\(float\) ## helper of a one-pole low-pass set up in constructors; the Svf has its own, in IRAM'
    '^fx::dsp::QuadratureOscillator::setRateHz\( ## called from constructors only'
    '^fx::dsp::Smoother::setTimeMs\( ## called from constructors only'
    '^fx::dsp::TwoStageSmoother::setTimeMs\( ## called from constructors only'
    '^fx::dsp::onePoleKeepPerFrame\( ## called from the smoothers setTimeMs, in constructors only'
    '^fx::dsp::\(anonymous namespace\)::(driftScaleFor|onePoleNoiseGain)\( ## set-up of the tape wobble, in its constructor'
    '^fx::effects::TapeCharacter::configured\( ## configuration, read once when the delay is built'
    '^fx::effects::TapeCharacter::none\( ## configuration, read once when the delay is built'
    '^fx::effects::TapeCharacter::withWobbleAtMaximum\( ## called from keptInRange, in the TapeDelay constructor only'
    '^fx::effects::TapeCharacter::wobbleDepthSum\( ## called from the TapeDelay constructor only'
    '^fx::effects::TapeCharacter::wobble\( ## called from the TapeDelay constructor only'
    '^fx::effects::TapeDelay::(usable|longestDelayOf)\( ## memory checks and a bisection, in the TapeDelay constructor only'
    '^fx::effects::\(anonymous namespace\)::(rateKeptInRange|keptInRange|wobbles)\( ## checks of the tape character, in the TapeDelay constructor only'
    '^fx::effects::\(anonymous namespace\)::(usablePieces|slice|branchMemory|diffusersIn|diffuserSliceStart|branchSliceStart|modulatedFrames|firstDelayFrames|allpassFrames|secondDelayFrames) ## slicing of the reverb memory, in the PlateReverb constructor only'
    '^fx::dsp::\(anonymous namespace\)::(below|delayKeptInLine|isEmpty)\( ## checks in constructors only'
)

# Functions that must be found in IRAM (a check that found nothing must not pass).
mustBeInIram=(
    'fx::panel::DubVoxBox::processAudio(float const*, float*, unsigned int)'
    'fx::panel::DubVoxBox::processReverb()'
    'fx::panel::DubVoxBox::setPanel(fx::panel::PanelState const&)'
)
# Also required in the box firmware (the esp32dev build), whose audio task links the inbox and the clip indicator.
boxFirmwareMustBeInIram=(
    'fx::panel::DubVoxBox::clipIndicator() const'
    'fx::controls::PanelInbox::latest()'
    'fx::controls::PanelInbox::reportClip()'
)
# Device functions the box firmware needs in IRAM, outside the core's pattern: looked up among all symbols.
# keepAwake: in flash the 689 Hz tone at the box output is 27 dB louder (tasks/D09-steady-cpu-load.md).
boxFirmwareDeviceMustBeInIram=(
    'fx::device::(anonymous namespace)::keepAwake()'
)
# Functions in IRAM when the firmware uses them. The linker drops a function nothing calls, so the bench firmware, which
# has no panel inbox, does not have these; in flash they fail the check like any other. The box firmware (esp32dev) links
# them: for it they are in mustBeInIram.
iramWhenLinked=(
    'fx::panel::DubVoxBox::clipIndicator() const'
    'fx::controls::PanelInbox::latest()'
    'fx::controls::PanelInbox::reportClip()'
)

workDir="$(mktemp -d)"
trap 'rm -rf "$workDir"' EXIT

isAllowed() {
    local name="$1" entry pattern
    for entry in "${allowList[@]}"; do
        pattern="${entry%% ## *}"
        [[ "$name" =~ $pattern ]] && return 0
    done
    return 1
}

# symbols.tsv: address, type, name with the LTO suffix stripped (mangled), the full symbol, demangled name; code symbols
# only.
listFunctions() {
    local elf="$1"
    "$nm" "$elf" | awk '$2 ~ /^[tTwW]$/ { name = $3; sub(/\$[A-Za-z_]+\$[0-9]+$/, "", name); print $1 "\t" $2 "\t" name "\t" $3 }' \
        >"$workDir/raw.tsv"
    cut -f3 "$workDir/raw.tsv" | "$cppfilt" >"$workDir/demangled.txt"
    paste "$workDir/raw.tsv" "$workDir/demangled.txt" >"$workDir/symbols.tsv"
}

# The functions the check looks at, as an extended regular expression on the demangled name.
CORE_PATTERN='^(fx::(panel|effects|dsp)::|fx::controls::PanelInbox::(latest|reportClip)[(])'
isCoreFunction() { [[ "$1" =~ $CORE_PATTERN ]]; }

# "caller<TAB>callee" (full symbol names) for every call in the firmware's IRAM text: call8, callx8 (through the symbol of
# the l32r that loaded its register, as -mlongcalls makes every call that is out of reach of call8) and a `j` to the
# entry of another function (a tail call). A target that is not a function entry (+0x offset) is literal data read as
# code, or a part of a function, and is ignored.
directCalls() {
    local elf="$1"
    "$objdump" -d "$elf" --start-address=0x$IRAM_FIRST --stop-address=0x$IRAM_LAST 2>/dev/null | awk '
        function entryOf(text,    name) {
            if (text !~ /^<.*>$/) return ""
            name = substr(text, 2, length(text) - 2)
            return name ~ /\+0x[0-9a-f]+$/ ? "" : name
        }
        /^[0-9a-f]+ <.*>:$/ { caller = entryOf(substr($2, 1, length($2) - 1)); delete loaded; next }
        $1 ~ /:$/ && caller != "" {
            op = $3
            if (op == "l32r") {
                register = $4; sub(/,$/, "", register)
                loaded[register] = ""
                if (match($0, /\([0-9a-f]+ <[^>]*>\)$/)) {
                    text = substr($0, RSTART + 1, RLENGTH - 2); sub(/^[0-9a-f]+ /, "", text)
                    loaded[register] = entryOf(text)
                }
            } else if (op == "call8") {
                callee = entryOf($NF)
                if (callee != "") print caller "\t" callee
            } else if (op == "callx8") {
                callee = loaded[$NF]
                if (callee != "") print caller "\t" callee
            } else if (op == "j") {
                callee = entryOf($NF)
                if (callee != "" && callee != caller) print caller "\t" callee
            }
        }' | sort -u
}

checkFirmware() {
    local elf="$1" failed=0
    if [[ ! -f "$elf" ]]; then
        echo "hot code check: $elf not found (build it first)"
        return 1
    fi
    echo "hot code check: $elf"
    listFunctions "$elf"

    local inIram=0 inFlash=0 allowed=0 address type mangled name
    : >"$workDir/iram-names.txt"
    while IFS=$'\t' read -r address type mangled full name; do
        isCoreFunction "$name" || continue
        if [[ ! "$address" < "$IRAM_FIRST" && ! "$address" > "$IRAM_LAST" ]]; then
            inIram=$((inIram + 1))
            echo "$name" >>"$workDir/iram-names.txt"
        elif isAllowed "$name"; then
            allowed=$((allowed + 1))
        else
            inFlash=$((inFlash + 1))
            echo "  FAIL in flash at 0x$address: $name"
            failed=1
        fi
    done <"$workDir/symbols.tsv"

    echo "  fx:: functions in IRAM: $inIram, in flash and not allowed: $inFlash, in flash and allowed (setup): $allowed"
    if [[ "$inIram" -eq 0 ]]; then
        echo "  FAIL: no function of the core in IRAM"
        failed=1
    fi
    local wanted required=("${mustBeInIram[@]}")
    [[ "$elf" == */esp32dev/* ]] && required+=("${boxFirmwareMustBeInIram[@]}")
    for wanted in "${required[@]}"; do
        if grep -qxF "$wanted" "$workDir/iram-names.txt"; then
            echo "  in IRAM: $wanted"
        else
            echo "  FAIL not found in IRAM: $wanted"
            failed=1
        fi
    done

    if [[ "$elf" == */esp32dev/* ]]; then
        for wanted in "${boxFirmwareDeviceMustBeInIram[@]}"; do
            local where
            where="$(awk -F'\t' -v name="$wanted" '$5 == name { print $1; exit }' "$workDir/symbols.tsv")"
            if [[ -n "$where" && ! "$where" < "$IRAM_FIRST" && ! "$where" > "$IRAM_LAST" ]]; then
                echo "  in IRAM: $wanted"
            else
                echo "  FAIL not found in IRAM: $wanted"
                failed=1
            fi
        done
    fi

    for wanted in "${iramWhenLinked[@]}"; do
        [[ " ${required[*]} " == *" $wanted "* ]] && continue
        if grep -qxF "$wanted" "$workDir/iram-names.txt"; then
            echo "  in IRAM: $wanted"
        else
            echo "  not in this firmware (nothing calls it yet): $wanted"
        fi
    done

    # A direct call from the core's IRAM code into the core's flash code is a function the marker missed.
    directCalls "$elf" >"$workDir/calls.tsv"
    # Addresses are compared as strings: an address like 400816e0 would be read as a number in exponent notation.
    awk -F'\t' -v first="$IRAM_FIRST" -v last="$IRAM_LAST" -v core="$CORE_PATTERN" '
        function inIram(address) { return (address "") >= (first "") && (address "") <= (last "") }
        NR == FNR { address[$4] = $1; demangled[$4] = $5; next }
        {
            if (!($1 in demangled) || demangled[$1] !~ core) next
            if (!($2 in demangled) || (inIram(address[$2]))) next
            if (demangled[$2] ~ core) print "FAIL\t" demangled[$1] "\t" demangled[$2]
            else print "INFO\t" demangled[$2]
        }' "$workDir/symbols.tsv" "$workDir/calls.tsv" >"$workDir/flash-calls.tsv"
    local kind from to
    while IFS=$'\t' read -r kind from to; do
        echo "  FAIL $from calls $to, which is in flash"
        failed=1
    done < <(grep -P '^FAIL\t' "$workDir/flash-calls.tsv")
    grep -P '^INFO\t' "$workDir/flash-calls.tsv" | cut -f2 >"$workDir/flash-callees.txt"

    echo "  information: flash functions outside fx:: called directly from the core's IRAM code:"
    sort -u "$workDir/flash-callees.txt" | sed 's/^/    /'
    return "$failed"
}

elfs=("$@")
[[ ${#elfs[@]} -gt 0 ]] || elfs=(.pio/build/esp32dev/firmware.elf .pio/build/device_bench/firmware.elf)
status=0
for elf in "${elfs[@]}"; do
    checkFirmware "$elf" || status=1
done
if [[ "$status" -eq 0 ]]; then echo "hot code check: ok"; else echo "hot code check: FAILED"; fi
exit "$status"
