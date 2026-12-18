#!/usr/bin/env python3
"""Gallium's audio regression tests (see docs/TESTING.md).

Plays each case in cases.json through gallium-render and compares the sound's
fingerprint (loudness and spectrum every 50 ms) with the reference stored in
reference/. A case fails when the sound has changed by more than its
tolerances: a different filter, envelope, tuning, level, stereo image, or a
node that went silent or produced NaNs.

When you change a sound on purpose, update the references and commit them:

    python3 tests/audio/run.py --update            # every case
    python3 tests/audio/run.py --update --case nylon-pluck

The changed reference files show up in the diff, so a reviewer can see which
patches sounded different. Two more checks need no references:

    python3 tests/audio/run.py --block-sweep   # same sound at any host buffer size
    python3 tests/audio/run.py --roundtrip     # saving and reopening changes nothing

Standard library only: no packages to install.
"""
import argparse, fnmatch, json, math, os, shutil, struct, subprocess, sys, tempfile, time, wave

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
REFS = os.path.join(HERE, "reference")
FORMAT_VERSION = 2

# --block-sweep renders every case at these block sizes as well as 512: one
# below the engine's 64-sample control grid, one that isn't a multiple of it,
# one larger. Each must match the 512 render (the engine makes them identical,
# or within float rounding; see docs/NOTES_BY_CLAUDE.md, "Pieces").
SWEEP_BLOCKS = (32, 100, 1024)
SWEEP_TOLERANCE = {"loudnessDb": 0.05, "levelDb": 0.2, "bandDb": 0.2, "bandRangeDb": 40, "floorDb": -60, "framesAllowed": 0.0}


# --------------------------------------------------------------------------- stimuli
def write_midi(path, notes, bpm):
    """A type-0 standard MIDI file: notes are [seconds, note, velocity, length(, channel)]."""
    ppq = 480
    tick = lambda s: int(round(s * bpm / 60.0 * ppq))
    events = []
    for n in notes:
        t, note, vel, ln = n[:4]
        ch = (n[4] - 1) if len(n) > 4 else 0
        events.append((tick(t), 1, 0x90 | ch, note, vel))
        events.append((tick(t + ln), 0, 0x80 | ch, note, 0))   # offs sort before ons at the same tick
    events.sort()
    def vlq(v):
        out = [v & 0x7F]; v >>= 7
        while v: out.insert(0, (v & 0x7F) | 0x80); v >>= 7
        return bytes(out)
    track = vlq(0) + bytes([0xFF, 0x51, 0x03]) + int(60e6 / bpm).to_bytes(3, "big")
    last = 0
    for t, _, status, a, b in events:
        track += vlq(t - last) + bytes([status, a, b]); last = t
    track += vlq(0) + bytes([0xFF, 0x2F, 0x00])
    with open(path, "wb") as f:
        f.write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, ppq))
        f.write(b"MTrk" + struct.pack(">I", len(track)) + track)

class Noise:
    """A deterministic noise source (the same on every machine, unlike random)."""
    def __init__(self, seed=12345): self.s = seed
    def __call__(self):
        self.s = (self.s * 1103515245 + 12345) & 0x7FFFFFFF
        return self.s / 0x3FFFFFFF - 1.0

def generate_input(kind, seconds, rate):
    """Test audio for effect patches. 'loop': a saw chord in bursts with noise
    hits and a sine kick. 'voice': a buzzing voice whose vowel moves."""
    n = int(seconds * rate); L = [0.0] * n; R = [0.0] * n
    noise = Noise()
    if kind == "loop":
        freqs = [110.0, 164.8, 220.0, 277.2]
        for i in range(n):
            t = i / rate; beat = t * 2.0; ph = beat - int(beat)
            env = math.exp(-ph * 3.0) * 0.12
            s = sum(((t * f) % 1.0) * 2 - 1 for f in freqs) * env
            if int(beat) % 2 == 0: s += math.sin(2 * math.pi * 55 * t * (1 + 2 * math.exp(-ph * 30))) * math.exp(-ph * 8) * 0.5
            else: s += noise() * math.exp(-ph * 14) * 0.35
            L[i] = s; R[i] = s * 0.9 + 0.1 * (((t * 330.0) % 1.0) * 2 - 1) * env
    elif kind == "voice":
        # a 110 Hz buzz through two resonators whose frequencies glide (a vowel moving)
        y1 = y2 = z1 = z2 = 0.0
        for i in range(n):
            t = i / rate
            src = ((t * 110.0) % 1.0) * 2 - 1
            f1 = 500 + 300 * math.sin(2 * math.pi * 0.7 * t); f2 = 1500 + 700 * math.sin(2 * math.pi * 0.45 * t)
            out = 0.0
            for f, st in ((f1, 0), (f2, 1)):
                r = 0.985; w = 2 * math.pi * f / rate; a1 = -2 * r * math.cos(w); a2 = r * r
                if st == 0: y = src - a1 * y1 - a2 * y2; y2, y1 = y1, y; out += y * 0.02
                else: z = src - a1 * z1 - a2 * z2; z2, z1 = z1, z; out += z * 0.015
            gate = 1.0 if (t % 1.0) < 0.8 else 0.0
            L[i] = R[i] = out * gate
        # At a level a real vocal track has: about -20 dBFS RMS while sounding,
        # peaks no higher than -6 dBFS.
        sounding = [x for x in L if x != 0.0]
        rms = math.sqrt(sum(x * x for x in sounding) / max(1, len(sounding)))
        peak = max(abs(x) for x in L) or 1.0
        gain = min(0.1 / rms if rms > 0 else 1.0, 0.5 / peak)
        L = [x * gain for x in L]; R = list(L)
    else:
        raise ValueError("unknown input kind " + kind)
    return L, R

def write_wav(path, L, R, rate):
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
        frames = bytearray()
        for l, r in zip(L, R):
            frames += struct.pack("<hh", int(max(-1, min(1, l)) * 32767), int(max(-1, min(1, r)) * 32767))
        w.writeframes(bytes(frames))


# --------------------------------------------------------------------------- comparison
def compare(ref, got, tol):
    """Returns (ok, summary, details). Quiet frames, and bands far below a
    frame's loudest band, are ignored: they're dominated by noise floor."""
    problems = []
    if got.get("nonFinite", 0):
        return False, "NaN/infinite samples", ["output contained %d NaN or infinite samples" % got["nonFinite"]]
    if ref.get("version") != got.get("version"):
        return False, "fingerprint format changed", ["reference is version %s, renderer wrote %s: run with --update" % (ref.get("version"), got.get("version"))]
    fr, fg = ref["frames"], got["frames"]
    if len(fr) != len(fg):
        return False, "length changed", ["reference has %d frames, this render %d" % (len(fr), len(fg))]
    dl = got["loudnessDb"] - ref["loudnessDb"]
    if abs(dl) > tol["loudnessDb"]:
        problems.append("overall loudness %+.2f dB (allowed ±%g)" % (dl, tol["loudnessDb"]))
    cols = ref["columns"]; floor = tol["floorDb"]; bad = 0; worst = (0.0, None, None)
    for i, (a, b) in enumerate(zip(fr, fg)):
        if max(a[0], b[0]) < floor: continue
        diffs = [(abs(b[0] - a[0]), 0, tol["levelDb"])]
        if max(a[1], b[1]) >= floor: diffs.append((abs(b[1] - a[1]), 1, tol["levelDb"]))
        top = max(max(a[2:]), max(b[2:]))
        for k in range(2, len(a)):
            if max(a[k], b[k]) >= max(floor, top - tol["bandRangeDb"]):
                diffs.append((abs(b[k] - a[k]), k, tol["bandDb"]))
        over = [(d, k) for d, k, lim in diffs if d > lim]
        if over:
            bad += 1
            d, k = max(over)
            if d > worst[0]: worst = (d, k, i)
    considered = sum(1 for a, b in zip(fr, fg) if max(a[0], b[0]) >= floor) or 1
    frac = bad / considered
    if frac > tol["framesAllowed"]:
        d, k, i = worst
        problems.append("%d of %d sounding frames differ (allowed %.0f%%); worst: %s off by %.1f dB at %.2f s"
                        % (bad, considered, tol["framesAllowed"] * 100, cols[k], d, i * ref["windowSeconds"]))
    summary = "loudness %+.2f dB, %d/%d frames over tolerance" % (dl, bad, considered)
    return not problems, summary, problems


# --------------------------------------------------------------------------- running
def find_renderer(explicit):
    for given in (explicit, os.environ.get("GALLIUM_RENDER")):
        if given:
            if not os.path.isfile(given): sys.exit("gallium-render not found at " + given)
            return os.path.abspath(given)
    names = ("gallium-render", "gallium-render.exe")
    for root, dirs, files in os.walk(REPO):
        dirs[:] = [d for d in dirs if d not in (".git", "_deps", "JuceLibraryCode")]
        for n in names:
            if n in files and os.access(os.path.join(root, n), os.X_OK):
                return os.path.join(root, n)
    sys.exit("Couldn't find gallium-render: build it (scripts/test.sh does) or pass --renderer PATH")

def merged(defaults, case):
    c = dict(defaults); c.update(case)
    tol = dict(defaults.get("tolerance", {})); tol.update(case.get("tolerance", {})); c["tolerance"] = tol
    return c

def run_case(renderer, case, stimuli, work, keep_audio, block=None, extra=(), tag=""):
    d = os.path.join(work, case["name"] + tag); os.makedirs(d, exist_ok=True)
    cmd = [renderer, os.path.join(REPO, case["patch"]), "--quiet", "--seed", "1", "--seconds", str(case["seconds"]),
           "--bpm", str(case["bpm"]), "--sample-rate", str(case["sampleRate"])]
    if block: cmd += ["--block", str(block)]
    cmd += list(extra)
    if case.get("notes"):
        notes = stimuli[case["notes"]] if isinstance(case["notes"], str) else case["notes"]
        mid = os.path.join(d, "notes.mid"); write_midi(mid, notes, case["bpm"]); cmd += ["--midi", mid]
    if case.get("input"):
        wav = os.path.join(work, "input-%s-%d.wav" % (case["input"], case["sampleRate"]))
        if not os.path.exists(wav):
            write_wav(wav, *generate_input(case["input"], case["seconds"], case["sampleRate"]), rate=case["sampleRate"])
        cmd += ["--input", wav]
    fp = os.path.join(d, "fingerprint.json"); cmd += ["--fingerprint", fp]
    if keep_audio:
        os.makedirs(keep_audio, exist_ok=True); cmd += ["-o", os.path.join(keep_audio, case["name"] + tag + ".wav")]
    t0 = time.time()
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode == 4:
        return None, (p.stderr or p.stdout).strip()[:400], time.time() - t0
    if p.returncode not in (0, 3) or not os.path.exists(fp):
        return None, "renderer failed (exit %d): %s" % (p.returncode, (p.stderr or p.stdout).strip()[:300]), time.time() - t0
    return json.load(open(fp)), None, time.time() - t0

def load_check_all(renderer):
    """Every patch in demos/ must at least load (no reference needed)."""
    failed = 0; count = 0
    for root, _, files in os.walk(os.path.join(REPO, "demos")):
        for f in sorted(files):
            if not f.endswith(".json") or f == "index.json": continue
            path = os.path.join(root, f)
            try:
                if json.load(open(path)).get("format") not in (None, "gallium-project", "gallium-graph"): continue
            except Exception:
                continue
            count += 1
            p = subprocess.run([renderer, path, "--check", "--quiet"], capture_output=True, text=True)
            if p.returncode != 0:
                failed += 1; print("  FAIL  %s: %s" % (os.path.relpath(path, REPO), p.stderr.strip()[:200]))
    print("%d demo patches loaded, %d failed" % (count - failed, failed))
    return failed == 0

def block_sweep(renderer, cases, stimuli, work, keep_audio):
    """Each case at several block sizes must sound like it does at 512."""
    print("Block sizes %s against 512, %d case%s" % (", ".join(map(str, SWEEP_BLOCKS)), len(cases), "" if len(cases) == 1 else "s"))
    failures = 0
    for c in cases:
        base, err, _ = run_case(renderer, c, stimuli, work, None, 512, tag="-512")
        if err:
            failures += 1; print("  FAIL     %-22s %s" % (c["name"], err)); continue
        bad = []
        for b in SWEEP_BLOCKS:
            got, err, _ = run_case(renderer, c, stimuli, work, keep_audio, b, tag="-%d" % b)
            if err:
                bad.append("block %d: %s" % (b, err)); continue
            ok, summary, problems = compare(base, got, SWEEP_TOLERANCE)
            if not ok: bad.append("block %d: %s" % (b, "; ".join(problems)))
        print("  %-8s %-22s %s" % ("FAIL" if bad else "ok", c["name"], "" if bad else "same at every size"))
        for line in bad: print("             - " + line)
        failures += 1 if bad else 0
    return failures

def roundtrip(renderer, cases, stimuli, work, keep_audio):
    """Saving each case's state (with its macros moved) and reopening it must change nothing."""
    print("Save and reopen, %d case%s" % (len(cases), "" if len(cases) == 1 else "s"))
    failures = 0
    for c in cases:
        _, err, secs = run_case(renderer, c, stimuli, work, keep_audio, extra=["--roundtrip"], tag="-roundtrip")
        print("  %-8s %-22s %s" % ("FAIL" if err else "ok", c["name"], err or "identical after reopening  (%.1f s)" % secs))
        failures += 1 if err else 0
    return failures

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--renderer", help="path to gallium-render (default: $GALLIUM_RENDER, or found in the repo's build folders)")
    ap.add_argument("--case", action="append", help="only cases matching this name (wildcards allowed); repeatable")
    ap.add_argument("--update", action="store_true", help="store this render as the new reference for the selected cases")
    ap.add_argument("--keep-audio", metavar="DIR", help="also write each case's audio to DIR, to listen to")
    ap.add_argument("--work", metavar="DIR", help="scratch folder (default: a temporary one)")
    ap.add_argument("--block", type=int, metavar="N", help="render in blocks of N samples instead of 512 (a host may use any size; the sound should not change)")
    ap.add_argument("--block-sweep", action="store_true", help="check each case sounds the same at block sizes %s as at 512" % ", ".join(map(str, SWEEP_BLOCKS)))
    ap.add_argument("--roundtrip", action="store_true", help="check that saving each case's plugin state and reopening it changes nothing")
    ap.add_argument("--list", action="store_true", help="list the cases and exit")
    ap.add_argument("--load-check-all", action="store_true", help="only check that every demo patch loads")
    a = ap.parse_args()

    spec = json.load(open(os.path.join(HERE, "cases.json")))
    defaults, stimuli = spec["defaults"], spec["stimuli"]
    cases = [merged(defaults, c) for c in spec["cases"]]
    if a.case: cases = [c for c in cases if any(fnmatch.fnmatch(c["name"], pat) for pat in a.case)]
    if a.list:
        for c in cases: print("%-22s %s" % (c["name"], c["patch"]))
        return 0
    renderer = find_renderer(a.renderer)
    if a.load_check_all:
        return 0 if load_check_all(renderer) else 1
    if not cases: sys.exit("No cases match " + ", ".join(a.case or []))

    work = a.work or tempfile.mkdtemp(prefix="gallium-audio-")
    os.makedirs(work, exist_ok=True); os.makedirs(REFS, exist_ok=True)
    if a.block_sweep or a.roundtrip:
        failures = block_sweep(renderer, cases, stimuli, work, a.keep_audio) if a.block_sweep else roundtrip(renderer, cases, stimuli, work, a.keep_audio)
        if not a.work: shutil.rmtree(work, ignore_errors=True)
        return 1 if failures else 0
    failures = 0
    print("Rendering %d case%s with %s" % (len(cases), "" if len(cases) == 1 else "s", renderer))
    for c in cases:
        got, err, secs = run_case(renderer, c, stimuli, work, a.keep_audio, a.block)
        ref_path = os.path.join(REFS, c["name"] + ".json")
        if err:
            failures += 1; print("  FAIL     %-22s %s" % (c["name"], err)); continue
        got.pop("renderSeconds", None)
        if a.update:
            if got.get("nonFinite"):
                failures += 1; print("  REFUSED  %-22s output contains NaN/infinity; not storing it" % c["name"]); continue
            with open(ref_path, "w") as f:
                json.dump({k: v for k, v in got.items() if k != "frames"}, f, indent=2)
            # frames one per line, so a changed sound shows as a readable diff
            txt = open(ref_path).read().rstrip()[:-1].rstrip() + ',\n  "frames": [\n' + \
                  ",\n".join("    " + json.dumps(fr) for fr in got["frames"]) + "\n  ]\n}\n"
            open(ref_path, "w").write(txt)
            print("  UPDATED  %-22s loudness %.1f dB, peak %.1f dB  (%.1f s)" % (c["name"], got["loudnessDb"], got["peakDb"], secs))
            continue
        if not os.path.exists(ref_path):
            failures += 1; print("  NEW      %-22s no reference yet: listen to it, then run with --update --case %s" % (c["name"], c["name"])); continue
        ok, summary, problems = compare(json.load(open(ref_path)), got, c["tolerance"])
        print("  %-8s %-22s %s  (%.1f s)" % ("ok" if ok else "FAIL", c["name"], summary, secs))
        for pr in problems: print("             - " + pr)
        failures += 0 if ok else 1
    if not a.work: shutil.rmtree(work, ignore_errors=True)
    if failures and not a.update:
        print("\n%d case%s changed. If the change was on purpose, listen (--keep-audio DIR), then run with --update and commit the references."
              % (failures, "" if failures == 1 else "s"))
    return 1 if failures else 0

if __name__ == "__main__":
    sys.exit(main())
