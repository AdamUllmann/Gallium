#!/usr/bin/env python3
"""
Makes the wavetables that come with Gallium (Resources/Wavetables).

Every wave is worked out here from its harmonics or a formula: nothing is
sampled, and nothing comes from anyone else's wavetables.

    pip install numpy soundfile
    python3 tools/wavetables/make_builtin.py              all of them
    python3 tools/wavetables/make_builtin.py "Hard Sync"  just that one

It also writes index.json, and prints how loud each table is along the way and
how much a blend of two neighbouring waves loses: waves whose harmonics don't
line up cancel each other half-way between.

A released table is never changed, since patches play it: an improved one gets
a new name.
"""
import json, os, sys
import numpy as np, soundfile as sf

N, TOP = 2048, 1023                 # samples in a wave, its highest harmonic
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'Resources', 'Wavetables')
H = np.arange(1, TOP + 1)
OVER = 16                           # shapes with corners are worked out this many times finer
T = np.arange(N * OVER) / (N * OVER)
TH = 2 * np.pi * T

def rng(seed): return np.random.default_rng(seed)
def smooth(x): return x * x * (3 - 2 * x)
def steps(n): return np.linspace(0, 1, n)
def geo(a, b, x): return a * (b / a) ** x

def from_harmonics(c):
    """c[h-1]: complex; |c| the level of harmonic h, its angle the phase of a sine."""
    X = np.zeros(N // 2 + 1, complex)
    X[1:TOP + 1] = np.asarray(c) * np.exp(-0.5j * np.pi) * N / 2
    return np.fft.irfft(X, N)

def harmonics(w):
    return np.fft.rfft(w)[1:TOP + 1] * 2 / N * np.exp(0.5j * np.pi)

def from_shape(y):
    """A cycle drawn finely, with only the harmonics that fit, and no DC."""
    X = np.fft.rfft(y)
    Z = np.zeros(N // 2 + 1, complex)
    Z[1:TOP + 1] = X[1:TOP + 1] / OVER
    return np.fft.irfft(Z, N)

def fine(c):
    """The same as from_harmonics(), drawn finely, to bend."""
    X = np.zeros(len(T) // 2 + 1, complex)
    X[1:TOP + 1] = np.asarray(c) * np.exp(-0.5j * np.pi) * len(T) / 2
    return np.fft.irfft(X, len(T))

def k_weight(f):
    """How loud the ear finds a frequency: BS.1770's two filters."""
    f = np.asarray(f, float)
    w = 1j * f
    f0, q, g = 1681.97, 0.7072, 10 ** (4.0 / 20)       # the shelf
    shelf = (g * w * w + np.sqrt(g) * f0 / q * w + f0 * f0) / (w * w + f0 / q * w + f0 * f0)
    f1, q1 = 38.135, 0.5003
    low = w * w / (w * w + f1 / q1 * w + f1 * f1)
    return np.abs(shelf * low)

def loudness(w, note=110.0):
    a = np.abs(harmonics(w)); f = H * note
    return np.sqrt(np.sum((a * k_weight(f))[f < 20000] ** 2 / 2)) + 1e-12

def balanced(frames, strength):
    """Evens out how loud the waves are, that much of the way."""
    l = np.array([loudness(f) for f in frames])
    ref = np.exp(np.mean(np.log(l)))
    return [f * (ref / x) ** strength for f, x in zip(frames, l)]

def even_phases(levels, seed, rounds=400):
    """Phases that keep these harmonics from peaking together, so the wave can
    be louder; the first starts with the cycle, as in all the others."""
    levels = np.asarray(levels, float)
    p = rng(seed).random(TOP) * 2 * np.pi
    for i in range(rounds):
        w = from_harmonics(levels * np.exp(1j * p))
        limit = np.max(np.abs(w)) * (0.70 + 0.25 * i / rounds)
        c = harmonics(np.clip(w, -limit, limit))
        p = np.where(levels > 1e-7, np.angle(c), p)
    return p - H * p[0]

# ---------------------------------------------------------------- Basics
def basic_shapes():
    # Each a sum of sines that start together, so nothing cancels on the way from one to the next.
    odd = H % 2 == 1
    sine = np.where(H == 1, 1.0, 0.0)
    triangle = np.where(odd, 1 / H ** 2, 0) * np.where(H // 2 % 2 == 0, 1, -1) * 8 / np.pi ** 2
    square = np.where(odd, 1 / H, 0) * 4 / np.pi
    saw = 1 / H * 2 / np.pi
    shapes = [sine, triangle, square, saw]
    out = [from_harmonics(a * (1 - t) + b * t) for a, b in zip(shapes, shapes[1:]) for t in np.linspace(0, 1, 8, endpoint=False)]
    out.append(from_harmonics(saw))
    return [w / np.max(np.abs(w)) for w in out]

def pulse_width():
    out = []
    for x in steps(64):
        w = geo(0.5, 0.07, x)
        c = 2 / (np.pi * H) * np.sin(np.pi * H * w)                  # about its middle, so both edges move
        out.append(from_harmonics(c * np.exp(1j * (np.pi / 2 - 2 * np.pi * H / 4))))
    return balanced(out, 0.4)

def harmonic_ladder():
    out = []
    for k in range(1, 33):
        c = np.where(H < k, 1.0 / H, 0.0)
        c[k - 1] = max(1.0 / k, 0.45)                                # the newest one sings
        out.append(from_harmonics(c))
    return balanced(out, 0.75)

def drawbars():
    order = [1, 8, 6, 4, 3, 2, 5]
    level = {1: 1.0, 8: 0.62, 6: 0.62, 4: 0.75, 3: 0.8, 2: 0.9, 5: 0.6}
    full = np.zeros(TOP)
    for h in order: full[h - 1] = level[h]
    phase = even_phases(full, 3)
    keys = []
    for n in range(1, len(order) + 1):
        c = np.zeros(TOP, complex)
        for h in order[:n]: c[h - 1] = level[h] * np.exp(1j * phase[h - 1])
        keys.append(c)
    out = []
    for i in range(len(keys) - 1):
        for t in np.linspace(0, 1, 4, endpoint=False): out.append(from_harmonics(keys[i] * (1 - t) + keys[i + 1] * t))
    out.append(from_harmonics(keys[-1]))
    return balanced(out, 0.8)

# ---------------------------------------------------------------- Analog
def hard_sync():
    return balanced([from_shape(1 - 2 * np.mod(geo(1, 7.5, x) * T, 1)) for x in steps(128)], 0.7)

def acid_sweep():
    out = []
    for x in steps(128):
        fc, k = geo(1.7, 80, x), 2.6 + 0.9 * smooth(min(1, x * 2.2))      # it squelches more once there's something to
        s = 1j * H / fc
        y = fine((1 + 0.45 * k) / ((1 + s) ** 4 + k) / H)
        out.append(from_shape(np.tanh(1.15 * y / np.sqrt(np.mean(y ** 2)))))
    return balanced(out, 0.75)

def wavefolder():
    out = []
    for x in steps(128):
        u = geo(0.7, 7.5, x) * np.sin(TH) + 0.35 * smooth(x)
        tri = 2 / np.pi * np.arcsin(np.sin(np.pi / 2 * u))
        out.append(from_shape(0.5 * tri + 0.5 * np.sin(np.pi / 2 * u) + 0.22 * smooth(x) * np.sin(TH)))
    return balanced(out, 0.6)

def reese():
    r = rng(5)
    beats = np.where(H <= 20, H, r.integers(9, 25, TOP))
    out = []
    for i in range(128):
        x = i / 128
        depth = np.where(H == 1, 0.0, np.where(H == 2, 0.55, 0.94))
        a = 1 / H * (1 - depth + depth * (0.5 + 0.5 * np.cos(2 * np.pi * beats * x)))
        out.append(from_shape(np.tanh(1.7 * fine(a))))
    return balanced(out, 0.35)

# ---------------------------------------------------------------- Digital
def fm_sweep():
    out = []
    for x in steps(96):
        i1, i2 = 6.4 * x ** 1.25, 2.4 * smooth(x)
        out.append(from_shape(np.sin(TH + i1 * np.sin(2 * TH + i2 * np.sin(TH))) + 0.3 * smooth(x) * np.sin(TH)))
    return balanced(out, 0.6)

def phase_bend():
    return balanced([from_shape((1 - T) * np.sin(2 * np.pi * geo(1, 18, x) * T) + 0.18 * x * np.sin(TH)) for x in steps(128)], 0.7)

def bit_steps():
    out = []
    for n in [64, 56, 48, 42, 36, 32, 28, 25, 22, 20, 18, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 3, 2]:
        out.append(from_shape(np.sin(2 * np.pi * (np.floor(T * n) + 0.5) / n)))
    return balanced(out, 0.5)

def glass():
    r = rng(11)
    partials = [2, 3, 5, 7, 9, 12, 15, 19, 24, 30, 37, 45]
    turns = [1, 1, 2, 1, 2, 1, 3, 2, 1, 3, 2, 3]
    starts = r.random(len(partials))
    level = np.zeros(TOP); level[0] = 1
    for h in partials: level[h - 1] = 0.45 / h ** 0.42
    phases = even_phases(level, 11)
    out = []
    for i in range(64):
        x = i / 64
        c = np.zeros(TOP, complex); c[0] = 1.0
        for h, t, s in zip(partials, turns, starts):
            p = phases[h - 1]
            c[h - 1] = 0.95 / h ** 0.42 * (0.5 + 0.5 * np.cos(2 * np.pi * (t * x + s))) ** 2.2 * np.exp(1j * p)
        out.append(from_harmonics(c))
    return balanced(out, 0.6)

# ---------------------------------------------------------------- Voice
def ooh_aah():
    f0 = 165.0
    #          the throat's resonances: how high, how loud (dB), how wide
    ooh = np.array([[330, 0, 90], [720, -12, 110], [2550, -32, 260], [3500, -40, 320], [4900, -56, 400]], float)
    ohh = np.array([[460, 0, 100], [820, -8, 120], [2750, -21, 260], [3500, -30, 320], [4900, -50, 400]], float)
    aah = np.array([[790, 0, 130], [1180, -4, 150], [2800, -17, 280], [3550, -25, 340], [4900, -42, 420]], float)
    f = H * f0
    def spectrum(v):
        a = np.zeros(TOP)
        for fr, db, bw in v:
            a += 10 ** (db / 20) / (1 + ((f - fr) / (bw * 0.75)) ** 2)
        a += 0.35 * np.exp(-((f - f0) / (0.7 * f0)) ** 2)             # the note itself never goes
        return a / (1 + (f / 5200.0) ** 6)
    phases = even_phases((spectrum(ooh) + spectrum(ohh) + spectrum(aah)) / 3, 21)
    out = []
    for x in steps(64):
        if x < 0.5: a, b, t = ooh, ohh, smooth(x * 2)
        else:       a, b, t = ohh, aah, smooth(x * 2 - 1)
        v = a * (1 - t) + b * t
        v[:, 0] = np.exp(np.log(a[:, 0]) * (1 - t) + np.log(b[:, 0]) * t)
        out.append(from_harmonics(spectrum(v) * np.exp(1j * phases)))
    return balanced(out, 0.8)

def overtone_singer():
    drone = 1.0 / H ** 1.25 * (0.55 + 1.1 * np.exp(-((H - 3.0) / 1.6) ** 2)) * np.exp(-(H / 26.0) ** 2)
    phases = even_phases(drone, 31)
    out = []
    for h in [4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16]:
        a = drone.copy()
        a += 0.95 * np.exp(-((H - h) / 0.42) ** 2)
        a += 0.10 * np.exp(-((H - 2 * h) / 0.8) ** 2)
        out.append(from_harmonics(a * np.exp(1j * phases)))
    return balanced(out, 0.8)

# ---------------------------------------------------------------- Bass
def growl():
    out = []
    for x in steps(128):
        wide = np.sin(np.pi * smooth(x) ** 0.85) ** 1.3                  # shut, open, and shut again on another vowel
        f1 = geo(2.0, 8.5, wide)
        f2 = geo(7.0, 30.0, smooth(x)) * (1 + 0.5 * wide)
        f3 = geo(30.0, 75.0, 0.3 * x + 0.7 * wide)
        def ring(f, q): return 1 / np.sqrt(1 + ((H / f - f / H) * q) ** 2)
        mouth = 1.1 * ring(f1, 2.4) + (0.25 + 0.95 * wide + 0.3 * x) * ring(f2, 4.5) + (0.05 + 0.6 * wide) * ring(f3, 5.0)
        a = 1.0 / H ** 0.72 * np.exp(-(H / geo(60, 420, wide)) ** 2) * (0.02 + mouth)
        a[0] += 0.22
        y = fine(a); y /= np.sqrt(np.mean(y ** 2))
        out.append(from_shape(np.tanh((0.75 + 0.75 * wide) * y)))
    return balanced(out, 0.6)

def bloom():
    first = np.zeros(TOP)                                            # octaves and fifths come before the rest
    for h in H:
        n = h
        while n % 2 == 0: n //= 2
        first[h - 1] = 1.0 if n == 1 else 0.75 if n == 3 else 0.35 if n in (5, 9) else 0.0
    def levels(x):
        edge = geo(0.8, 260, x ** 0.9)
        late = geo(0.5, 170, max(0.0, (x - 0.16) / 0.84) ** 1.05)
        def opened(e): return 1 / (1 + (H / e) ** 3.2) * (1 + 0.7 * np.exp(-(np.log2(H / e) / 0.8) ** 2))
        a = 1 / H ** 0.92 * (first * opened(edge) + (1 - first) * opened(late) * (0.25 + 0.75 * x))
        a[0] = 1.0
        return a
    phases = even_phases(levels(0.75), 41)
    out = [from_harmonics(levels(x) * np.exp(1j * phases)) for x in steps(96)]
    return balanced(out, 0.7)

def overdrive():
    out = []
    for x in steps(64):
        g, b = geo(0.25, 14, x), 0.28 * np.sin(np.pi * min(1.0, 0.25 + x * 0.75))
        y = np.tanh(g * (np.sin(TH) + b))
        out.append(from_shape(y / np.max(np.abs(y - y.mean()))))
    return balanced(out, 0.6)

def metal():
    out = []
    tilt = 1 / (1 + (H / 90.0) ** 1.1)
    for x in steps(96):
        i = geo(0.12, 4.2, x)
        y = np.sin(TH + i * np.sin(5 * TH) + 0.75 * i * np.sin(7 * TH + 1.6 * np.sin(3 * TH)))
        w = harmonics(from_shape(y)) * tilt
        w[0] += 0.25
        out.append(from_harmonics(w))
    return balanced(out, 0.75)

# ---------------------------------------------------------------- Motion
def drift():
    r = rng(51)
    phases = even_phases(np.where(H == 1, 0.8, 1 / H ** 1.05 * np.exp(-(H / 330.0) ** 2)), 51)
    octave = np.log2(H)
    grid = np.linspace(0, 10.1, 34)
    waves_ = [(r.normal(size=(len(grid),)), r.normal(size=(len(grid),))) for _ in range(3)]
    out = []
    for i in range(96):
        x = i / 96
        cloud = np.zeros(TOP)
        for k, (a, b) in enumerate(waves_, 1):
            amp = 0.85 / k ** 0.35
            cloud += amp * (np.interp(octave, grid, a) * np.cos(2 * np.pi * k * x) + np.interp(octave, grid, b) * np.sin(2 * np.pi * k * x))
        level = 1 / H ** 1.05 * np.exp(np.clip(cloud, -4, 2.2)) * np.exp(-(H / 330.0) ** 2)
        level[0] = 0.8
        out.append(from_harmonics(level * np.exp(1j * phases)))
    return balanced(out, 0.85)

def comb():
    out = []
    for x in steps(128):
        d, g = geo(0.21, 0.0085, x), 0.62                                # a flanger with the feedback up
        teeth = (1 - g * g) / (1 - 2 * g * np.cos(2 * np.pi * H * d) + g * g)
        y = fine(teeth / H ** 0.95)
        out.append(from_shape(np.tanh(0.85 * y / np.sqrt(np.mean(y ** 2)))))
    return balanced(out, 0.8)

TABLES = [
    ('Basics', 'Basic Shapes', basic_shapes, 'Sine, triangle, square and saw, and everything in between'),
    ('Basics', 'Pulse Width', pulse_width, 'A square that narrows to a thin, reedy pulse'),
    ('Basics', 'Harmonic Ladder', harmonic_ladder, 'A sine that gains one harmonic at a time'),
    ('Basics', 'Drawbars', drawbars, 'An organ with one stop after another pulled out'),
    ('Analog', 'Hard Sync', hard_sync, 'The classic tearing lead: a saw that keeps starting over'),
    ('Analog', 'Acid Sweep', acid_sweep, 'A saw through a squelching filter as it opens'),
    ('Analog', 'Wavefolder', wavefolder, 'A sine folded over and over, from warm to wild'),
    ('Analog', 'Reese', reese, 'Detuned saws drifting past each other. It loops'),
    ('Digital', 'FM Sweep', fm_sweep, 'One sine bending another, from pure to clanging'),
    ('Digital', 'Phase Bend', phase_bend, 'The glossy resonance of early digital synths'),
    ('Digital', 'Bit Steps', bit_steps, 'A sine cut into fewer and fewer steps'),
    ('Digital', 'Glass', glass, 'Bell-like harmonics that come and go. It loops'),
    ('Voice', 'Ooh Aah', ooh_aah, 'A soft choir opening from ooh to aah'),
    ('Voice', 'Overtone Singer', overtone_singer, 'A low hum with a whistle on top, one note per wave'),
    ('Bass', 'Bloom', bloom, 'A soft sub that opens into rich harmonics'),
    ('Bass', 'Overdrive', overdrive, 'A sine pushed until it clips'),
    ('Bass', 'Growl', growl, 'A snarling mouth that opens and closes'),
    ('Bass', 'Metal', metal, 'Clashing steel, from a hum to a scrape'),
    ('Motion', 'Drift', drift, 'Harmonics that wander slowly, for pads. It loops'),
    ('Motion', 'Comb', comb, 'Notches sweeping through a saw, like a flanger'),
]

def write(name, frames):
    a = np.array([f - f.mean() for f in frames])
    a = a / np.max(np.abs(a)) * 0.999
    sf.write(f'{OUT}/{name}.flac', np.round(a.flatten() * 32767).astype(np.int16), 44100, subtype='PCM_16', format='FLAC', compression_level=1.0)
    return a

def read(name):
    return sf.read(f'{OUT}/{name}.flac')[0].reshape(-1, N)

if __name__ == '__main__':
    only = sys.argv[1:]
    index = []
    for category, name, make, text in TABLES:
        index.append({'file': name + '.flac', 'category': category, 'description': text})
        if not only or name in only: write(name, make())
        a = read(name)
        l = 20 * np.log10([loudness(w) for w in a])
        # how much quieter half-way between two waves is than the two, all in all and above the 24th harmonic
        def dip(lo):
            C = np.array([np.abs(harmonics(w))[lo:] ** 2 for w in a]).sum(1)
            M = np.array([np.sum(np.abs(harmonics((a[i] + a[i + 1]) / 2))[lo:] ** 2) for i in range(len(a) - 1)])
            A = (C[1:] + C[:-1]) / 2
            keep = A > C.max() * 1e-4
            return 10 * np.log10(np.min((M / np.maximum(A, 1e-20))[keep])) if keep.any() else 0
        crest = 20 * np.log10(np.max(np.abs(a), 1) / np.sqrt(np.mean(a ** 2, 1)))
        print(f'{name:16s} {len(a):4d} waves {os.path.getsize(f"{OUT}/{name}.flac") / 1024:6.0f} KB  loudness {l.min():6.1f}..{l.max():6.1f} step {np.max(np.abs(np.diff(l))):4.2f} dB  blend dip {dip(0):5.2f} high {dip(24):6.2f}  crest {crest.min():.1f}..{crest.max():.1f}')
    json.dump({'wavetables': index}, open(OUT + '/index.json', 'w'), indent=2)
    print('total', sum(os.path.getsize(f'{OUT}/{f}') for f in os.listdir(OUT)) / 1024, 'KB')
