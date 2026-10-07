"""Objective checks of executed SINE firmware, including negative controls."""

from __future__ import annotations

import argparse
import array
import hashlib
import json
import math
import os
import time

from dt2_machine_dsp import OUT, REPO, Dsp, read_frames


def source_file(name):
    data = array.array("f")
    data.frombytes((OUT / name).read_bytes())
    return data


def timeline():
    frames = read_frames(OUT / "type-7.dtfr")
    trig = next(i for i, f in enumerate(frames) if f[0x22:0x24] != b"\0\0")
    return [frames[0]] * (150 - trig) + frames


def numeric():
    source = source_file("type-7-stock-sine-source.f32")
    begin = 151 * 64  # Firmware's real trigger latch adds one DSP frame.
    if len(source) != 96000 or not all(map(math.isfinite, source)):
        raise AssertionError("Wrong source length or non-finite signal")
    error = max(
        abs(
            source[begin + i]
            - 0.125
            * max(0, min(1, i / 480, (24000 - i) / 480))
            * math.sin(2 * math.pi * i * 440 / 96000)
        )
        for i in range(24000)
    )
    crossings = []
    for i in range(begin + 1000, begin + 22000):
        if source[i] <= 0 < source[i + 1]:
            crossings.append(i - source[i] / (source[i + 1] - source[i]))
    hz = 96000 * (len(crossings) - 1) / (crossings[-1] - crossings[0])
    peak = max(map(abs, source))
    assert error <= 1e-4 and abs(hz - 440) <= 1 and peak <= 0.126
    assert not any(source[:begin]) and not any(source[begin + 24000 :])
    stock = json.loads((OUT / "type-6-stock.json").read_text())
    isolation = json.loads((OUT / "type-6-stock-sine.json").read_text())
    clone = json.loads((OUT / "type-7-route.json").read_text())
    comparator = json.loads((OUT / "type-7-stock-comparator.json").read_text())
    assert stock["pcm_sha256"] == isolation["pcm_sha256"]
    assert clone["pcm_sha256"] == comparator["pcm_sha256"]
    return {
        "ok": True,
        "hz": hz,
        "source_peak": peak,
        "max_analytic_error": error,
        "stock_pcm_unchanged": True,
        "clone_pcm_equal_with_identical_controls": True,
        "silence_before_and_after": True,
    }


def run_case(case):
    frames = timeline()
    blob_name = "TEST_BLOB.bin" if case == "negative" else "SINE_BLOB.bin"
    dsp = Dsp((OUT / blob_name).read_bytes())
    source, audio = array.array("f"), array.array("f")
    state_points = {}
    count = 650 if case == "state" else 1500
    steady = frames[-1]
    trigger = frames[150]
    stock_steady = read_frames(OUT / "type-6.dtfr")[-1]
    started = time.monotonic()
    for i in range(count):
        wire = frames[i] if i < len(frames) else steady
        if case == "state":
            if i == 220 or i == 500:
                wire = trigger
            elif 300 <= i < 400:
                wire = stock_steady
        audio.extend(dsp.frame(wire))
        source.extend(dsp.source)
        if case == "state" and i in (221, 302, 401, 499, 501):
            state_points[i] = [dsp.core.peek(0x200F0100 + 4 * j) for j in range(8)]
    report = {
        "case": case,
        "seconds": time.monotonic() - started,
        "frames": count,
        "pcm_sha256": hashlib.sha256(audio.tobytes()).hexdigest(),
        "source_peak": max(map(abs, source)),
        "state_points": state_points,
        "dsp_blob_sha256": hashlib.sha256((OUT / blob_name).read_bytes()).hexdigest(),
    }
    assert all(map(math.isfinite, source))
    if case == "repeat":
        reference = json.loads((OUT / "type-7-stock-sine.json").read_text())
        assert report["pcm_sha256"] == reference["pcm_sha256"], "Repeat PCM mismatch"
        report["byte_identical_repeat"] = True
    elif case == "negative":
        # Analyze exactly 44 periods in the original tone's sustain interval.
        window = source[14400:24000]
        mean = sum(window) / len(window)
        sine = (
            sum(
                (v - mean) * math.sin(2 * math.pi * 440 * i / 96000)
                for i, v in enumerate(window)
            )
            * 2
            / len(window)
        )
        cosine = (
            sum(
                (v - mean) * math.cos(2 * math.pi * 440 * i / 96000)
                for i, v in enumerate(window)
            )
            * 2
            / len(window)
        )
        amplitude = math.hypot(sine, cosine)
        assert amplitude < 0.00125, "440 Hz survives with the new hook disabled"
        report["disabled_hook_440hz_amplitude"] = amplitude
    else:
        reference = source[151 * 64 : 171 * 64]
        assert source[221 * 64 : 241 * 64] == reference, (
            "Retrigger did not restart phase/envelope"
        )
        assert state_points[302] == [0] * 8, "Switch-away did not clear state"
        assert not any(source[401 * 64 : 500 * 64]), "Tone resumed without a trigger"
        assert source[501 * 64 : 521 * 64] == reference, (
            "Trigger after mode switch differed"
        )
        report["retrigger_and_switch_checks"] = True
    report["ok"] = True
    (OUT / f"verify-{case}.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    os.chdir(REPO)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", choices=["numeric", "repeat", "negative", "state"])
    args = parser.parse_args()
    report = numeric() if args.case == "numeric" else run_case(args.case)
    (OUT / f"verify-{args.case}.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2), flush=True)


if __name__ == "__main__":
    main()
