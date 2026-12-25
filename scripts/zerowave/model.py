# SPDX-License-Identifier: MIT
"""Step 2 of fit.py: the kernel of pass 3 as a model, and its fit.

output = mean + sum of weight * (source pixel - mean), and then the anti-ringing. The weight is the sum of steerable
tables, each multiplied by a direction factor and by an amount. The amounts and anti-ringing come from a small network
(9 measurements and a constant, 8 tanh units) that sees the local source neighbourhood and pass 2.

Architectures (--arch):
  full6x6     : original 6x6 + 4x4 kernel, 8 terms (52 LUT fetches + 9 gathers)
  balanced4x4 : 4x4-only kernel, 8 terms (32 LUT fetches + 4 gathers, ~2x faster on Intel Arc 140T)
  fast4x4     : 4x4-only kernel, 4 terms (16 LUT fetches + 4 gathers, ~2.5-3x faster on Intel Arc 140T)

Profiles (--profile):
  default      : original balanced fit (reproduces ZeroWave43.glsl byte-for-byte with --arch full6x6)
  ps5_gameplay : tuned for 30/60 fps PS5 gameplay in motion (GTA, Ace Combat, open-world TAA): reduces softref
                 dampening, boosts motion/blur/3D action clips & custom_clips, adds 4x dark-HUD halo penalty,
                 and fixes the dark-pixel anti-ringing gate to check lo instead of hi.
"""
import json
import time

import numpy as np

from samples import ENTRIES, FILMS, FLAT, SIZE, by_position, reads, sample_file, sets

HIDDEN = 8
STRENGTH = 0.15  # default fine-detail target boost; 0 for films to leave grain alone
RIDGE = 2e-5

# Table kind (see samples.py) and direction factor. t1, t2: cosine and sine of twice the edge direction.
TERMS_FULL6X6 = [
    ('s', lambda t1, t2: np.ones_like(t1)), ('a', lambda t1, t2: t1),
    ('d', lambda t1, t2: t2), ('s', lambda t1, t2: np.ones_like(t1)),
    ('S', lambda t1, t2: np.ones_like(t1)), ('S', lambda t1, t2: t1 ** 2 - t2 ** 2),
    ('E', lambda t1, t2: 2 * t1 * t2), ('A', lambda t1, t2: t1),
]
TERMS_BALANCED4X4 = [
    ('S', lambda t1, t2: np.ones_like(t1)), ('A', lambda t1, t2: t1),
    ('D', lambda t1, t2: t2), ('S', lambda t1, t2: np.ones_like(t1)),
    ('S', lambda t1, t2: np.ones_like(t1)), ('S', lambda t1, t2: t1 ** 2 - t2 ** 2),
    ('E', lambda t1, t2: 2 * t1 * t2), ('A', lambda t1, t2: t1),
]
TERMS_FAST4X4 = [
    ('S', lambda t1, t2: np.ones_like(t1)), ('A', lambda t1, t2: t1),
    ('D', lambda t1, t2: t2), ('S', lambda t1, t2: np.ones_like(t1)),
]
TERMS = TERMS_FULL6X6

ARCHS = {
    'full6x6': {'terms': TERMS_FULL6X6, 'taps': 6, 'lut_fetches': 52, 'gathers': 9},
    'balanced4x4': {'terms': TERMS_BALANCED4X4, 'taps': 4, 'lut_fetches': 32, 'gathers': 4},
    'fast4x4': {'terms': TERMS_FAST4X4, 'taps': 4, 'lut_fetches': 16, 'gathers': 4},
}

ACTION_3D_CLIPS = ('GTAV', 'WITCHER3', 'Fallout4', 'CSGO', 'RUST', 'EuroTruckSimulator2')
PROFILES = {
    'default': {
        'strength': 0.15,
        'halo_weight': 1.0,
        'dark_ref': 'hi',
        'source_weights': {},
        'action_weight': 1.0,
        'static_weight': 1.0,
        'custom_weight': 1.0,
    },
    'ps5_gameplay': {
        'strength': 0.22,
        'halo_weight': 4.0,
        'dark_ref': 'lo',
        'source_weights': {'softref': 0.25, 'blur': 1.35, 'bilinear': 1.30, 'motion_taa': 1.50},
        'action_weight': 1.40,
        'static_weight': 0.35,
        'custom_weight': 2.20,
    },
}

CENTRE = [14, 15, 20, 21]  # the 2x2 nearest of the 6x6 source pixels
INNER4X4 = [7, 8, 9, 10, 13, 14, 15, 16, 19, 20, 21, 22, 25, 26, 27, 28]


def _set_multiplier(name, source, profile_cfg):
    m = profile_cfg['source_weights'].get(source, 1.0)
    if name.startswith('custom_'):
        m *= profile_cfg['custom_weight']
    elif name.startswith('motion_') or any(name.startswith(c + '_') for c in ACTION_3D_CLIPS):
        m *= profile_cfg['action_weight']
    elif name.startswith('Hearthstone_'):
        m *= profile_cfg['static_weight']
    return m


def measurements(r, taps=6):
    """The inputs of the network. None of them changes when the picture is turned or mirrored."""
    t, energy, tiny = r['t'].astype('f4') / 219, r['xx'] + r['yy'], 1e-4
    q2 = t[:, CENTRE]
    q4 = t[:, INNER4X4]
    outer = t if taps == 6 else q4

    def level(a):
        return (np.log2(a * a + tiny) + 8) / 4
    return np.stack([
        np.ones_like(energy),
        (np.log2(energy + tiny) + 8) / 4,                                               # gradient energy
        np.log2((r['lap'] + tiny) / (energy + tiny)),                                   # second differences vs gradient
        np.sqrt((r['xx'] - r['yy']) ** 2 + 4 * r['xy'] ** 2) / (energy + FLAT) * 2 - 1, # direction coherence
        level(q2.max(1) - q2.min(1)),                                                   # contrast in 2x2, 4x4, outer
        level(q4.max(1) - q4.min(1)),
        level(outer.max(1) - outer.min(1)),
        level(4 * (q2.mean(1) - q4.mean(1))),                                           # line or dot
        level(q2[:, 0] + q2[:, 3] - q2[:, 1] - q2[:, 2]),                               # checkerboard or corner
        q2.mean(1) * 2 - 1], 1).astype('f4')                                            # brightness


class Samples:
    """All samples, grouped by position between the source pixels"""
    def __init__(self, arch='full6x6', profile='default', include_custom=False, include_motion_taa=False):
        taps = ARCHS[arch]['taps']
        pcfg = PROFILES[profile]
        groups = {}
        for name, _, source, _, _, weight in sets(include_custom=include_custom, include_motion_taa=include_motion_taa):
            sf = sample_file(name)
            if not sf.exists():
                continue
            z = np.load(sf)
            rows, share = z['rows'], (1 / z['p'] / z['total']).astype('f4')
            x, energy = measurements(rows, taps=taps), rows['xx'] + rows['yy'] + FLAT
            direction = np.stack([(rows['xx'] - rows['yy']) / energy, 2 * rows['xy'] / energy], 1)
            strength = 0. if name[4:].startswith(FILMS) else pcfg['strength']
            mult = _set_multiplier(name, source, pcfg)
            for fx, fy, q in by_position(rows):
                groups.setdefault((fx, fy), []).append((
                    rows['t'][q], x[q], direction[q], rows['o'][q], rows['d'][q] * strength,
                    1 / z['error'] * weight * mult * share[q],
                ))
        if not groups:
            raise SystemExit('No sample files found in build/zerowave/samples/. Run `fit.py samples` first.')
        self.groups = {k: [np.concatenate(a) for a in zip(*v)] for k, v in groups.items()}

    def chunks(self, n=32768):
        for (fx, fy), v in self.groups.items():
            for i in range(0, len(v[0]), n):
                yield fx, fy, [a[i:i + n] for a in v]


class Kernel:
    """a: (inputs, units). b: (1 + units, tables + 1), the last column is for anti-ringing. tables: free entries."""
    def __init__(self, a=None, b=None, tables=None, arch='full6x6', profile='default'):
        self.arch = arch
        self.profile = profile
        terms = ARCHS[arch]['terms']
        if a is None:
            rng = np.random.default_rng(0)
            a = rng.normal(0, .5, (10, HIDDEN))
            a[0] *= 2
            b = rng.normal(0, .1, (HIDDEN + 1, len(terms)))
            b[0] = 1
            b = np.concatenate([b, np.zeros((HIDDEN + 1, 1))], 1)
        self.a, self.b, self.tables = a, b, tables

    @property
    def terms(self):
        return ARCHS[self.arch]['terms']

    @property
    def taps(self):
        return ARCHS[self.arch]['taps']

    @classmethod
    def load(cls, path):
        d = json.loads(path.read_text())
        return cls(np.array(d['a']), np.array(d['b']), [np.array(t) for t in d['tables']],
                   arch=d.get('arch', 'full6x6'), profile=d.get('profile', 'default'))

    def save(self, path):
        path.write_text(json.dumps({
            'arch': self.arch, 'profile': self.profile,
            'a': self.a.tolist(), 'b': self.b.tolist(), 'tables': [t.tolist() for t in self.tables],
        }) + '\n')

    def parameters(self):
        return np.concatenate([self.a.ravel(), self.b.ravel(), *self.tables])

    def set(self, p):
        a, b = self.a.size, self.b.size
        self.a, self.b = p[:a].reshape(self.a.shape).copy(), p[a:a + b].reshape(self.b.shape).copy()
        self.tables = np.split(p[a + b:].copy(), np.cumsum([len(ENTRIES[k]) for k, _ in self.terms])[:-1])

    def network(self, x):
        z = np.tanh(x @ self.a.astype('f4'))
        h = np.concatenate([np.ones((len(z), 1), 'f4'), z], 1)
        amounts = h @ self.b.astype('f4')
        return amounts[:, :-1], amounts[:, -1], h, 1 - z * z

    def _mean(self, t):
        return t.mean(1, keepdims=True) if self.taps == 6 else t[:, INNER4X4].mean(1, keepdims=True)

    def linear(self, fx, fy, v):
        """The part that is linear in the table entries: for the start values"""
        t, x, direction, o, *_ = v
        t = t.astype('f4') / 219
        mean = self._mean(t)
        t -= mean
        amounts = self.network(x)[0] * np.stack([f(*direction.T) for _, f in self.terms], 1)
        seen = {k: t @ reads(fx, fy)[k] for k in {k for k, _ in self.terms}}
        return np.concatenate([seen[k] * amounts[:, [i]] for i, (k, _) in enumerate(self.terms)], 1), o - mean[:, 0]

    def output(self, fx, fy, v, derivatives):
        """output - mean, original - mean, and the derivatives of the output for all parameters"""
        t, x, direction, o, *_ = v
        nearest = t[:, CENTRE].astype('f4') / 219
        t = t.astype('f4') / 219
        mean = self._mean(t)
        t -= mean
        seen = {k: t @ reads(fx, fy)[k] for k in {k for k, _ in self.terms}}
        amounts, back, h, slope = self.network(x)
        factor = np.stack([f(*direction.T) for _, f in self.terms], 1)
        amounts = amounts * factor
        parts = np.stack([seen[k] @ self.tables[i].astype('f4') for i, (k, _) in enumerate(self.terms)], 1)
        out = (parts * amounts).sum(1)
        # Anti-ringing: what goes past the 2x2 nearest pixels is taken back, and all of it on dark edges.
        # In ps5_gameplay profile, gate on lo (darkest pixel in 2x2) so black pixels beside bright HUD text stay clean.
        nearest = nearest - mean
        lo, hi = nearest.min(1), nearest.max(1)
        past = out - np.clip(out, lo, hi)
        gate_src = lo if PROFILES[self.profile]['dark_ref'] == 'lo' else hi
        bright = np.clip((gate_src + mean[:, 0] - 16 / 219 - .03) / .12, 0, 1)
        bright = bright * bright * (3 - 2 * bright)
        back = 1 / (1 + np.exp(-np.clip(back, -30, 30)))
        share, dshare = 1 + (back - 1) * bright, back * (1 - back) * bright
        out, target = out - share * past, o - mean[:, 0]
        if not derivatives:
            return out, target, None
        passed = np.where(past != 0, 1 - share, 1)[:, None].astype('f4')
        db = np.concatenate([parts * factor * passed, (-past * dshare)[:, None]], 1).astype('f4')
        da = (db @ self.b[1:].T.astype('f4')) * slope
        return out, target, np.concatenate(
            [(x[:, :, None] * da[:, None, :]).reshape(len(t), -1), (h[:, :, None] * db[:, None, :]).reshape(len(t), -1)]
            + [seen[k] * (amounts[:, [i]] * passed) for i, (k, _) in enumerate(self.terms)], 1)


def _pixel_weights(kernel, v, out, target):
    w = v[5]
    hw = PROFILES[kernel.profile]['halo_weight']
    if hw <= 1.0:
        return w
    # Extra penalty when dark pixels near bright HUD/text overshoot the training target (C1-continuous at out == target + v[4])
    t_hi = v[0][:, CENTRE].max(1).astype('f4') / 219
    dark_orig = v[3] < (24.0 / 219.0)
    near_bright = t_hi > (110.0 / 219.0)
    overshoot = out > (target + v[4])
    return np.where(dark_orig & near_bright & overshoot, w * hw, w)


def error(kernel, samples):
    total = 0
    for fx, fy, v in samples.chunks():
        out, target, _ = kernel.output(fx, fy, v, False)
        w = _pixel_weights(kernel, v, out, target)
        total += float((w * (target + v[4] - out) ** 2).sum(dtype=float))
    return total


def equations(kernel, samples, start=False):
    """Normal equations of one step, or of the tables alone, and the error"""
    aa = ab = total = 0
    for fx, fy, v in samples.chunks():
        if start:
            j, rest = kernel.linear(fx, fy, v)
            rest = rest + v[4]
            w = np.sqrt(v[5])[:, None]
        else:
            out, target, j = kernel.output(fx, fy, v, True)
            rest = target + v[4] - out
            w = np.sqrt(_pixel_weights(kernel, v, out, target))[:, None]
        j *= w
        rest = rest * w[:, 0]
        aa, ab = aa + (j.T @ j).astype(float), ab + (j.T @ rest).astype(float)
        total += float((rest.astype(float) ** 2).sum())
    return aa, ab, total


def fit(progress, seconds, arch='full6x6', profile='default', include_custom=False, include_motion_taa=False):
    """Stops after some seconds, and goes on from the progress file when it is run again"""
    began = time.time()
    samples = Samples(arch=arch, profile=profile, include_custom=include_custom, include_motion_taa=include_motion_taa)
    if progress.exists():
        z = np.load(progress)
        kernel = Kernel(arch=arch, profile=profile)
        damping, errors, done = float(z['damping']), list(z['errors']), bool(z['done'])
        kernel.set(z['parameters'])
    else:
        kernel, damping, errors, done = Kernel(arch=arch, profile=profile), 1e-2, [], False
        aa, ab, _ = equations(kernel, samples, start=True)
        x = np.linalg.solve(aa + np.eye(len(aa)) * RIDGE * np.trace(aa) / len(aa), ab)
        kernel.set(np.concatenate([kernel.a.ravel(), kernel.b.ravel(), x]))
    while not done:
        aa, ab, now = equations(kernel, samples)
        errors.append(now)
        p, better = kernel.parameters(), False
        for _ in range(7):
            diagonal = np.diag(aa).copy()
            diagonal += 1e-7 * diagonal.max()
            kernel.set(p + np.linalg.solve(aa + np.diag(diagonal) * damping, ab))
            new = error(kernel, samples)
            better = new < now
            if better:
                break
            damping *= 5
        if not better:
            kernel.set(p)
        damping = max(damping / 4, 1e-7)
        done = not better or now - new < 3e-5 * now or len(errors) > 30
        np.savez(progress, parameters=kernel.parameters(), damping=damping, errors=errors, done=done)
        print(f'[{arch}/{profile}] step {len(errors)}: error {now:.6f}, {time.time() - began:.0f} s', flush=True)
        if not done and time.time() - began > seconds:
            raise SystemExit('more to do, run it again')
    return kernel
