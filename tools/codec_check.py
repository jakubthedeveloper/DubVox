#!/usr/bin/env python3
"""Codec path check on the device, through a USB audio mixer (SPEC section 10, stage 2).

The box runs the codec check firmware (tools/codec_check/main.cpp): LINE IN goes to the codec
output with a fixed delay. This script plays test signals on one USB output channel that reaches
the box input (an aux send), records the box output on one USB input channel, and talks to the
firmware over serial to switch the wet path on and off.

Because of the delay, a sine sweep recorded at the box output gives two impulse responses: the
analog dry path (if the DRY switch is on) and the wet path through the codec, 250 ms later. The
wet path is measured against the dry one, so the mixer's own gain and response cancel out.

Measured:
  - codec input level for the test sine, from the firmware (dBFS), and the send level that would
    reach full scale with the same mixer settings;
  - noise at the box output with the wet path on and off;
  - wet path gain and frequency response relative to the dry path, latency beyond the fixed delay,
    2nd and 3rd harmonic of the wet path.

Setup used on 2026-12-18, an Allen & Heath ZEDi-10 over USB: USB outputs 1-2 feed mixer
channel 3, whose aux send goes to the box input; the box output is on mixer channel 1, which is
USB input 1. Bring the aux send to the box down on the channel that records the box (no loop).

Usage:
  pio run -e codec_check -t upload
  python3 tools/codec_check.py [--device hw:ZEDi10] [--play-channel 1] [--record-channel 1]

Before measuring, the script checks that both USB devices are there and that a short sine goes
the whole way (USB -> mixer -> box input -> codec -> box output -> mixer -> USB), and stops with
the failing segment named otherwise. See docs/hardware-testing.md.

Recordings, the report and a response plot go to renders/codec-check/ (git-ignored).
Needs numpy, arecord and aplay (alsa-utils).
"""

import argparse
import fcntl
import os
import re
import statistics
import struct
import subprocess
import sys
import termios
import threading
import time
import wave
from pathlib import Path

import numpy as np

SAMPLE_RATE = 48000
DEVICE_CHANNELS = 4
FULL_SCALE = 2**31

SWEEP_SECONDS = 6.0
SWEEP_LOW_HZ = 20.0
SWEEP_HIGH_HZ = 20000.0
SWEEP_FADE_SECONDS = 0.05
LEAD_SECONDS = 0.5
TAIL_SECONDS = 1.5
NOISE_SECONDS = 3.0
SINE_SECONDS = 3.0
SINE_HZ = 1000.0

# Searching for the second path in the impulse response: the wet copy comes the firmware delay
# plus the codec and I2S buffering after the dry one.
EXTRA_LATENCY_LIMIT_S = 0.12
PATH_FOUND_BELOW_PEAK_DB = 40.0
IR_WINDOW_BEFORE_S = 0.005
IR_WINDOW_AFTER_S = 0.1
# The dry path counts as present when its peak stands this far above the impulse response floor.
PATH_FOUND_ABOVE_FLOOR_DB = 20.0

RESPONSE_BAND_HZ = (50.0, 15000.0)
RECORDING_CLIP_DBFS = -1.0
RESPONSE_TABLE_HZ = (31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000)
REFERENCE_HZ = 1000.0
HARMONIC_BAND_HZ = (500.0, 2000.0)
NOISE_BAND_HZ = (20.0, 20000.0)
HUM_HZ = (50.0, 100.0, 150.0)
# Preflight: the sine must stand this far above the idle level at the codec and above the noise in
# the recording.
PATH_CHECK_SECONDS = 2.0
PATH_MARGIN_DB = 20.0


# ---- Serial link to the firmware


class Firmware:
    LEVEL = re.compile(r"(\w+)=(-?[\d.]+)")

    def __init__(self, port):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attributes = termios.tcgetattr(self.fd)
        attributes[0] = 0  # iflag
        attributes[1] = 0  # oflag
        attributes[2] = termios.CS8 | termios.CREAD | termios.CLOCAL  # cflag
        attributes[3] = 0  # lflag
        attributes[4] = attributes[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, attributes)
        # DTR and RTS drive EN and IO0 on the board: release both so the board keeps running.
        fcntl.ioctl(self.fd, termios.TIOCMBIC, struct.pack("I", termios.TIOCM_DTR | termios.TIOCM_RTS))
        self.lines = []
        self.lock = threading.Lock()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        pending = b""
        while True:
            try:
                chunk = os.read(self.fd, 256)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            pending += chunk
            while b"\n" in pending:
                line, pending = pending.split(b"\n", 1)
                with self.lock:
                    self.lines.append((time.monotonic(), line.decode(errors="replace").strip()))

    def send(self, command):
        # The newline first ends whatever stray characters the box has received so far.
        os.write(self.fd, f"\n{command}\n".encode())

    def levels_between(self, start, end):
        with self.lock:
            lines = [line for stamp, line in self.lines if start <= stamp <= end]
        return [self.parse(line) for line in lines if line.startswith("level ")]

    def wait_for_level(self, timeout=3.0):
        start = time.monotonic()
        self.send("status")
        while time.monotonic() - start < timeout:
            levels = self.levels_between(start, time.monotonic())
            if levels:
                return levels[-1]
            time.sleep(0.05)
        raise RuntimeError("no status line from the firmware: is the codec check flashed and the port right?")

    def set_wet(self, on):
        self.send("wet on" if on else "wet off")
        time.sleep(0.6)  # Let the delay line flush through and the change settle.

    @classmethod
    def parse(cls, line):
        return {key: float(value) for key, value in cls.LEVEL.findall(line)}


# ---- Audio through the USB mixer


def write_wav(path, channels_int32, rate=SAMPLE_RATE):
    data = np.ascontiguousarray(np.stack(channels_int32, axis=1).astype("<i4"))
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(data.shape[1])
        wav.setsampwidth(4)
        wav.setframerate(rate)
        wav.writeframes(data.tobytes())


def read_wav(path):
    with wave.open(str(path), "rb") as wav:
        frames = wav.readframes(wav.getnframes())
        channels = wav.getnchannels()
    return np.frombuffer(frames, dtype="<i4").reshape(-1, channels)


def to_int32(signal):
    return np.round(np.clip(signal, -1.0, 1.0 - 2**-31) * FULL_SCALE).astype(np.int64)


def play_and_record(args, signal, work_dir, name):
    """Plays signal (floats, full scale 1) on the play channel; returns the record channel and the
    monotonic time span during which the signal played."""
    silence = np.zeros_like(signal)
    playback = [to_int32(signal) if channel == args.play_channel - 1 else to_int32(silence)
                for channel in range(DEVICE_CHANNELS)]
    play_path = work_dir / f".play-{name}.wav"
    record_path = work_dir / f".record-{name}.wav"
    write_wav(play_path, playback)

    record_frames = len(signal) + int(1.0 * SAMPLE_RATE)
    recorder = subprocess.Popen(
        ["arecord", "-q", "-D", args.device, "-c", str(DEVICE_CHANNELS), "-f", "S32_LE",
         "-r", str(SAMPLE_RATE), "-s", str(record_frames), "-t", "wav", str(record_path)])
    time.sleep(0.3)
    started = time.monotonic()
    subprocess.run(["aplay", "-q", "-D", args.device, str(play_path)], check=True)
    finished = time.monotonic()
    if recorder.wait() != 0:
        raise RuntimeError(f"arecord failed on {args.device}")

    recorded = read_wav(record_path)[:, args.record_channel - 1].astype(np.float64) / FULL_SCALE
    write_wav(work_dir / f"{name}.wav", [to_int32(recorded)])
    play_path.unlink()
    record_path.unlink()
    return recorded, (started, finished)


# ---- Test signals


def sine(level_db, seconds):
    t = np.arange(int(seconds * SAMPLE_RATE)) / SAMPLE_RATE
    signal = 10 ** (level_db / 20) * np.sin(2 * np.pi * SINE_HZ * t)
    return faded(signal)


def faded(signal):
    fade = int(SWEEP_FADE_SECONDS * SAMPLE_RATE)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0, np.pi, fade))
    signal = signal.copy()
    signal[:fade] *= ramp
    signal[-fade:] *= ramp[::-1]
    return signal


def sweep(level_db):
    """Exponential sweep (Farina), with silence before and after."""
    t = np.arange(int(SWEEP_SECONDS * SAMPLE_RATE)) / SAMPLE_RATE
    rate = np.log(SWEEP_HIGH_HZ / SWEEP_LOW_HZ)
    phase = 2 * np.pi * SWEEP_LOW_HZ * SWEEP_SECONDS / rate * (np.exp(t * rate / SWEEP_SECONDS) - 1)
    body = faded(10 ** (level_db / 20) * np.sin(phase))
    return np.concatenate([np.zeros(int(LEAD_SECONDS * SAMPLE_RATE)), body,
                           np.zeros(int(TAIL_SECONDS * SAMPLE_RATE))])


def harmonic_offset_s(order):
    """How much earlier the impulse response of the given harmonic appears (Farina)."""
    return SWEEP_SECONDS * np.log(order) / np.log(SWEEP_HIGH_HZ / SWEEP_LOW_HZ)


# ---- Analysis


def impulse_response(played, recorded):
    length = 1 << int(np.ceil(np.log2(len(recorded) + len(played))))
    spectrum_in = np.fft.rfft(played, length)
    spectrum_out = np.fft.rfft(recorded, length)
    frequencies = np.fft.rfftfreq(length, 1 / SAMPLE_RATE)
    in_band = (frequencies >= SWEEP_LOW_HZ) & (frequencies <= SWEEP_HIGH_HZ)
    floor = 1e-6 * np.max(np.abs(spectrum_in)) ** 2
    response = spectrum_out * np.conj(spectrum_in) / (np.abs(spectrum_in) ** 2 + floor)
    response[~in_band] = 0
    return np.fft.irfft(response, length)


def window(ir, centre, before=IR_WINDOW_BEFORE_S, after=IR_WINDOW_AFTER_S):
    indices = np.arange(centre - int(before * SAMPLE_RATE), centre + int(after * SAMPLE_RATE)) % len(ir)
    segment = ir[indices]
    taper = int(0.002 * SAMPLE_RATE)
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0, np.pi, taper))
    segment[:taper] *= ramp
    segment[-taper:] *= ramp[::-1]
    return segment


def spectrum(segment, length=1 << 16):
    return np.fft.rfftfreq(length, 1 / SAMPLE_RATE), np.fft.rfft(segment, length)


def db(value):
    return 20 * np.log10(np.maximum(np.abs(value), 1e-12))


def band_mean_db(frequencies, values, band):
    mask = (frequencies >= band[0]) & (frequencies <= band[1])
    return float(np.mean(db(values[mask])))


def strongest_near(ir, centre_s, low_s, high_s):
    start = int((centre_s + low_s) * SAMPLE_RATE)
    stop = int((centre_s + high_s) * SAMPLE_RATE)
    indices = np.arange(start, stop) % len(ir)
    best = indices[np.argmax(np.abs(ir[indices]))]
    return int(best), float(abs(ir[best]))


def ir_floor(ir, peak):
    """Median magnitude well away from the paths: the noise floor of the impulse response."""
    far = np.roll(np.abs(ir), -peak)[len(ir) // 4: len(ir) // 2]
    return float(np.median(far))


def find_paths(ir, delay_s):
    """Returns (dry index or None, wet index), from the impulse response of the wet-on sweep."""
    peak = int(np.argmax(np.abs(ir)))
    peak_value = abs(ir[peak])
    threshold = peak_value * 10 ** (-PATH_FOUND_BELOW_PEAK_DB / 20)
    floor = ir_floor(ir, peak) * 10 ** (PATH_FOUND_ABOVE_FLOOR_DB / 20)
    peak_s = peak / SAMPLE_RATE
    # Peak is wet: the dry copy is about delay_s earlier.
    earlier, earlier_value = strongest_near(ir, peak_s - delay_s, -EXTRA_LATENCY_LIMIT_S, 0.002)
    # Peak is dry: the wet copy is about delay_s later.
    later, later_value = strongest_near(ir, peak_s + delay_s, -0.002, EXTRA_LATENCY_LIMIT_S)
    candidates = []
    if earlier_value > max(threshold, floor):
        candidates.append((earlier_value, earlier, peak))
    if later_value > max(threshold, floor):
        candidates.append((later_value, peak, later))
    if not candidates:
        return None, peak
    _, dry, wet = max(candidates)
    return dry, wet


def noise_report(recorded):
    segment = recorded[int(0.3 * SAMPLE_RATE): -int(0.3 * SAMPLE_RATE)]
    segment = segment * np.hanning(len(segment))
    power = np.abs(np.fft.rfft(segment)) ** 2
    frequencies = np.fft.rfftfreq(len(segment), 1 / SAMPLE_RATE)
    # Scale so a full-scale sine reads 0 dBFS RMS -3 dB, as RMS of the time signal.
    norm = np.sum(np.hanning(len(segment)) ** 2)
    band = (frequencies >= NOISE_BAND_HZ[0]) & (frequencies <= NOISE_BAND_HZ[1])
    rms = np.sqrt(2 * np.sum(power[band]) / norm / len(segment))
    hum = {}
    for hz in HUM_HZ:
        near = (frequencies >= hz - 2) & (frequencies <= hz + 2)
        hum[hz] = float(10 * np.log10(max(2 * np.sum(power[near]) / norm / len(segment), 1e-24)))
    return float(db(rms)), hum


# ---- Preflight: the hardware is connected and the signal goes the whole way


def check_devices(args):
    if not os.path.exists(args.port):
        raise RuntimeError(f"no serial port {args.port}: is the box connected over USB?")
    cards = subprocess.run(["aplay", "-l"], capture_output=True, text=True).stdout
    card = args.device.split(":", 1)[-1].split(",")[0]
    if f"[{card}]" not in cards:
        raise RuntimeError(f"no ALSA card {card} for {args.device}: is the mixer connected over USB? (aplay -l)")


def tone_above_surroundings_db(recorded):
    """How far the test sine stands above the noise next to it, in the middle of the recording."""
    middle = recorded[int(0.8 * SAMPLE_RATE): int(0.8 * SAMPLE_RATE) + SAMPLE_RATE]
    power = np.abs(np.fft.rfft(middle * np.hanning(len(middle)))) ** 2
    frequencies = np.fft.rfftfreq(len(middle), 1 / SAMPLE_RATE)
    tone = np.sum(power[np.abs(frequencies - SINE_HZ) <= 5])
    around = (np.abs(frequencies - SINE_HZ) > 20) & (np.abs(frequencies - SINE_HZ) <= 300)
    return float(10 * np.log10(max(tone, 1e-30) / max(np.median(power[around]) * 11, 1e-30)))


def check_path(args, firmware, idle_rms, out):
    """Plays a short sine and checks each half of the path: USB to the codec input (seen by the
    firmware) and the box output to the USB recording."""
    recorded, span = play_and_record(args, sine(args.level, PATH_CHECK_SECONDS), out, "path-check")
    (out / "path-check.wav").unlink()
    at_codec = median_of(firmware.levels_between(span[0] + 0.6, span[1] - 0.3), "in_rms") - idle_rms
    if not at_codec >= PATH_MARGIN_DB:
        raise RuntimeError(
            f"the test sine does not reach the box input (codec level {at_codec:+.1f} dB over idle): check the "
            f"USB output {args.play_channel}, the mixer channel it feeds, its aux send and the cable to the box")
    at_recording = tone_above_surroundings_db(recorded)
    if not at_recording >= PATH_MARGIN_DB:
        raise RuntimeError(
            f"the box output does not reach the recording ({at_recording:+.1f} dB over the noise): check the "
            f"cable from the box, the mixer channel and USB input {args.record_channel}")
    return at_codec, at_recording


# ---- Report


def response_svg(path, frequencies, values_db, title):
    width, height, margin = 720, 360, 50
    low, high = 20.0, 20000.0
    top, bottom = 6.0, -24.0

    def x(hz):
        return margin + (np.log10(hz) - np.log10(low)) / (np.log10(high) - np.log10(low)) * (width - 2 * margin)

    def y(level):
        return margin + (top - np.clip(level, bottom, top)) / (top - bottom) * (height - 2 * margin)

    mask = (frequencies >= low) & (frequencies <= high)
    points = " ".join(f"{x(f):.1f},{y(v):.1f}" for f, v in zip(frequencies[mask][::8], values_db[mask][::8]))
    grid = []
    for hz in (20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000):
        grid.append(f'<line x1="{x(hz):.1f}" y1="{margin}" x2="{x(hz):.1f}" y2="{height - margin}" '
                    f'stroke="#ddd"/><text x="{x(hz):.1f}" y="{height - margin + 16}" font-size="11" '
                    f'text-anchor="middle">{hz if hz < 1000 else f"{hz // 1000}k"}</text>')
    for level in range(int(bottom), int(top) + 1, 6):
        grid.append(f'<line x1="{margin}" y1="{y(level):.1f}" x2="{width - margin}" y2="{y(level):.1f}" '
                    f'stroke="{"#999" if level == 0 else "#ddd"}"/><text x="{margin - 6}" y="{y(level) + 4:.1f}" '
                    f'font-size="11" text-anchor="end">{level}</text>')
    path.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" font-family="sans-serif">'
        f'<rect width="100%" height="100%" fill="white"/>{"".join(grid)}'
        f'<text x="{width / 2}" y="24" font-size="14" text-anchor="middle">{title}</text>'
        f'<text x="{width / 2}" y="{height - 10}" font-size="11" text-anchor="middle">Hz</text>'
        f'<text x="14" y="{height / 2}" font-size="11" transform="rotate(-90 14 {height / 2})" '
        f'text-anchor="middle">dB</text>'
        f'<polyline fill="none" stroke="#c03" stroke-width="1.5" points="{points}"/></svg>\n')


def median_of(levels, key):
    values = [level[key] for level in levels if key in level]
    return statistics.median(values) if values else float("nan")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--device", default="hw:ZEDi10", help="ALSA device of the USB mixer")
    parser.add_argument("--play-channel", type=int, default=1, help="USB output channel that feeds the box, from 1")
    parser.add_argument("--record-channel", type=int, default=1, help="USB input channel with the box output, from 1")
    parser.add_argument("--port", default="/dev/ttyUSB0", help="serial port of the box")
    parser.add_argument("--level", type=float, default=-20.0, help="peak level of the test signals, dBFS")
    parser.add_argument("--out", default="renders/codec-check", help="output directory")
    args = parser.parse_args()
    if args.level > -6.0:
        parser.error("--level above -6 dBFS: keep the send low, the box input has no clamp (docs/analog)")

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    check_devices(args)
    firmware = Firmware(args.port)
    status = firmware.wait_for_level()
    delay_s = status.get("delay_ms", 250.0) / 1000.0
    firmware.set_wet(True)
    at_codec, at_recording = check_path(args, firmware, status.get("in_rms", -120.0), out)
    report = []

    def say(line=""):
        print(line)
        report.append(line)

    say(f"Codec check, {time.strftime('%Y-%m-%d %H:%M')}")
    say(f"device {args.device}, play channel {args.play_channel}, record channel {args.record_channel}, "
        f"test level {args.level:.1f} dBFS peak, firmware delay {delay_s * 1000:.0f} ms")
    say(f"path check: the sine is {at_codec:.0f} dB over idle at the codec and {at_recording:.0f} dB over the noise "
        f"in the recording")
    say()

    # Noise with the wet path off and on.
    firmware.set_wet(False)
    silence = np.zeros(int(NOISE_SECONDS * SAMPLE_RATE))
    recorded, _ = play_and_record(args, silence, out, "noise-wet-off")
    noise_off, hum_off = noise_report(recorded)
    firmware.set_wet(True)
    recorded, span = play_and_record(args, silence, out, "noise-wet-on")
    noise_on, hum_on = noise_report(recorded)
    idle = firmware.levels_between(span[0] + 0.5, span[1])

    # Codec input level for a sine.
    recorded, span = play_and_record(args, sine(args.level, SINE_SECONDS), out, "sine-1k")
    during = firmware.levels_between(span[0] + 0.6, span[1] - 0.6)
    in_rms = median_of(during, "in_rms")
    in_peak = median_of(during, "in_peak")
    clipped = sum(level.get("clipped", 0) for level in during)

    say("Codec input (firmware)")
    say(f"  idle:              {median_of(idle, 'in_rms'):6.1f} dBFS RMS, peak {median_of(idle, 'in_peak'):6.1f} dBFS")
    say(f"  1 kHz sine:        {in_rms:6.1f} dBFS RMS, peak {in_peak:6.1f} dBFS, clipped samples {clipped:.0f}")
    full_scale = args.level - in_peak
    say(f"  full scale at:     about {full_scale:+.1f} dBFS peak on USB output {args.play_channel} with these "
        f"mixer settings" + (" (out of reach from USB)" if full_scale > 0 else ""))
    say(f"  unused slot peak:  {median_of(during, 'other_peak'):6.1f} dBFS (should stay at the floor)")
    say(f"  I2S errors:        {median_of(during, 'errors'):.0f}")
    say()
    say("Box output noise, 20 Hz to 20 kHz (record channel, dBFS RMS)")
    say(f"  wet off:           {noise_off:6.1f}   hum 50/100/150 Hz: "
        + " / ".join(f"{hum_off[hz]:.1f}" for hz in HUM_HZ))
    say(f"  wet on:            {noise_on:6.1f}   hum 50/100/150 Hz: "
        + " / ".join(f"{hum_on[hz]:.1f}" for hz in HUM_HZ))
    added = 10 * np.log10(max(10 ** (noise_on / 10) - 10 ** (noise_off / 10), 1e-24))
    say(f"  added by the wet path: {added:6.1f}" if noise_on > noise_off + 0.5
        else "  added by the wet path: below what this measurement can separate (< 0.5 dB change)")
    say()

    # Sweep.
    played = sweep(args.level)
    recorded, _ = play_and_record(args, played, out, "sweep")
    ir = impulse_response(played, recorded)
    dry, wet = find_paths(ir, delay_s)
    recorded_peak = float(db(np.max(np.abs(recorded))))
    frequencies, wet_spectrum = spectrum(window(ir, wet))
    reference = np.argmin(np.abs(frequencies - REFERENCE_HZ))

    say("Wet path (sweep)")
    say(f"  recording peak:    {recorded_peak:6.1f} dBFS" + ("  CLIPPED? lower the record channel gain"
                                                         if recorded_peak > RECORDING_CLIP_DBFS else ""))
    if dry is None:
        say("  no dry path found: DRY switch off? Wet response below is absolute, mixer included,")
        say("  and the latency cannot be separated from the USB round trip.")
        relative = wet_spectrum
        title = "Wet path, absolute (mixer included)"
    else:
        _, dry_spectrum = spectrum(window(ir, dry))
        relative = wet_spectrum / np.where(np.abs(dry_spectrum) > 0, dry_spectrum, 1e-12)
        extra_ms = ((wet - dry) % len(ir)) / SAMPLE_RATE * 1000 - delay_s * 1000
        say(f"  latency beyond the {delay_s * 1000:.0f} ms delay: {extra_ms:.2f} ms (codec, I2S buffers)")
        title = "Wet path relative to the dry path"
    response_db = db(relative)
    level_1k = response_db[reference]
    say(f"  gain at 1 kHz:     {level_1k:+.1f} dB" + (" relative to the dry path" if dry is not None else ""))
    in_band = (frequencies >= RESPONSE_BAND_HZ[0]) & (frequencies <= RESPONSE_BAND_HZ[1])
    deviation = response_db[in_band] - level_1k
    say(f"  response {RESPONSE_BAND_HZ[0]:.0f} Hz to {RESPONSE_BAND_HZ[1] / 1000:.0f} kHz: "
        f"{deviation.min():+.1f} to {deviation.max():+.1f} dB around the 1 kHz level")
    say("  response, dB" + (" relative to the dry path" if dry is not None else "") + ":")
    say("    " + "  ".join(f"{hz:>6}" for hz in RESPONSE_TABLE_HZ))
    say("    " + "  ".join(f"{response_db[np.argmin(np.abs(frequencies - hz))]:6.1f}" for hz in RESPONSE_TABLE_HZ))
    for order in (2, 3):
        harmonic = window(ir, wet - int(harmonic_offset_s(order) * SAMPLE_RATE), 0.005, 0.04)
        _, harmonic_spectrum = spectrum(harmonic)
        ratios = []
        for hz in np.geomspace(*HARMONIC_BAND_HZ, 12):
            fundamental = wet_spectrum[np.argmin(np.abs(frequencies - hz))]
            product = harmonic_spectrum[np.argmin(np.abs(frequencies - order * hz))]
            ratios.append(db(product / fundamental))
        say(f"  harmonic {order}:        {np.median(ratios):6.1f} dB re fundamental "
            f"(input {HARMONIC_BAND_HZ[0]:.0f} Hz to {HARMONIC_BAND_HZ[1] / 1000:.0f} kHz, approximate)")
    response_svg(out / "wet-response.svg", frequencies, response_db - level_1k, title + ", 0 dB at 1 kHz")
    say()
    say(f"Files in {out}/: noise-wet-off.wav, noise-wet-on.wav, sine-1k.wav, sweep.wav, wet-response.svg, report.txt")
    (out / "report.txt").write_text("\n".join(report) + "\n")
    firmware.set_wet(True)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(f"codec_check: {error}")
