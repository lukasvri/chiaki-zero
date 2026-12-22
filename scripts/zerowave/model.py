# SPDX-License-Identifier: MIT
"""Step 2 of fit.py: the kernel of pass 3 as a model, and its fit.

output = mean + sum of weight * (source pixel - mean), and then the anti-ringing. The weight is the sum of eight tables, each
multiplied by a direction factor and by an amount. The eight amounts, and how much ringing is taken back, come from a small
network (9 measurements and a constant, 8 tanh units) that sees only the 6x6 source pixels and pass 2. The network, the tables and the
anti-ringing are fitted together, with damped Gauss-Newton steps (Levenberg-Marquardt).
"""
import json
import time

import numpy as np

from samples import ENTRIES, FILMS, FLAT, SIZE, by_position, reads, sample_file, sets

HIDDEN = 8
STRENGTH = 0.15         # how much fine detail of the original is added to the target; 0 for the films, to leave the grain alone
RIDGE = 2e-5
# kind of table (see samples.py) and direction factor. t1, t2: cosine and sine of twice the edge direction, as in the shader
TERMS = [('s', lambda t1, t2: np.ones_like(t1)), ('a', lambda t1, t2: t1), ('d', lambda t1, t2: t2), ('s', lambda t1, t2: np.ones_like(t1)),
         ('S', lambda t1, t2: np.ones_like(t1)), ('S', lambda t1, t2: t1 ** 2 - t2 ** 2), ('E', lambda t1, t2: 2 * t1 * t2), ('A', lambda t1, t2: t1)]
CENTRE = [14, 15, 20, 21]   # the 2x2 nearest of the 6x6 source pixels


def measurements(r):
    """The inputs of the network. None of them changes when the picture is turned or mirrored."""
    t, energy, tiny = r['t'].astype('f4') / 219, r['xx'] + r['yy'], 1e-4
    q2, q4 = t[:, CENTRE], t.reshape(-1, 6, 6)[:, 1:5, 1:5].reshape(-1, 16)

    def level(a):
        return (np.log2(a * a + tiny) + 8) / 4
    return np.stack([
        np.ones_like(energy),
        (np.log2(energy + tiny) + 8) / 4,                       # gradient energy
        np.log2((r['lap'] + tiny) / (energy + tiny)),           # second differences against it: fine detail or a smooth ramp
        np.sqrt((r['xx'] - r['yy']) ** 2 + 4 * r['xy'] ** 2) / (energy + FLAT) * 2 - 1,     # how clear the direction is
        level(q2.max(1) - q2.min(1)),                           # contrast in the 2x2, 4x4 and 6x6 nearest pixels
        level(q4.max(1) - q4.min(1)),
        level(t.max(1) - t.min(1)),
        level(4 * (q2.mean(1) - q4.mean(1))),                   # a line or a dot
        level(q2[:, 0] + q2[:, 3] - q2[:, 1] - q2[:, 2]),       # a checkerboard, or a corner
        q2.mean(1) * 2 - 1], 1).astype('f4')                    # brightness


class Samples:
    """All samples, grouped by position between the source pixels"""
    def __init__(self):
        groups = {}
        for name, _, _, _, _, weight in sets():
            z = np.load(sample_file(name))
            rows, share = z['rows'], (1 / z['p'] / z['total']).astype('f4')
            x, energy = measurements(rows), rows['xx'] + rows['yy'] + FLAT
            direction = np.stack([(rows['xx'] - rows['yy']) / energy, 2 * rows['xy'] / energy], 1)
            strength = 0. if name[4:].startswith(FILMS) else STRENGTH
            for fx, fy, q in by_position(rows):
                groups.setdefault((fx, fy), []).append((rows['t'][q], x[q], direction[q], rows['o'][q], rows['d'][q] * strength,
                                                        1 / z['error'] * weight * share[q]))
        self.groups = {k: [np.concatenate(a) for a in zip(*v)] for k, v in groups.items()}

    def chunks(self, n=32768):
        for (fx, fy), v in self.groups.items():
            for i in range(0, len(v[0]), n):
                yield fx, fy, [a[i:i + n] for a in v]


class Kernel:
    """a: (inputs, units). b: (1 + units, tables + 1), the last column is for the anti-ringing. tables: free entries of each"""
    def __init__(self, a=None, b=None, tables=None):
        if a is None:
            rng = np.random.default_rng(0)
            a = rng.normal(0, .5, (10, HIDDEN))
            a[0] *= 2
            b = rng.normal(0, .1, (HIDDEN + 1, len(TERMS)))
            b[0] = 1
            b = np.concatenate([b, np.zeros((HIDDEN + 1, 1))], 1)
        self.a, self.b, self.tables = a, b, tables

    @classmethod
    def load(cls, path):
        d = json.loads(path.read_text())
        return cls(np.array(d['a']), np.array(d['b']), [np.array(t) for t in d['tables']])

    def save(self, path):
        path.write_text(json.dumps({'a': self.a.tolist(), 'b': self.b.tolist(), 'tables': [t.tolist() for t in self.tables]}) + '\n')

    def parameters(self):
        return np.concatenate([self.a.ravel(), self.b.ravel(), *self.tables])

    def set(self, p):
        a, b = self.a.size, self.b.size
        self.a, self.b = p[:a].reshape(self.a.shape).copy(), p[a:a + b].reshape(self.b.shape).copy()
        self.tables = np.split(p[a + b:].copy(), np.cumsum([len(ENTRIES[k]) for k, _ in TERMS])[:-1])

    def network(self, x):
        z = np.tanh(x @ self.a.astype('f4'))
        h = np.concatenate([np.ones((len(z), 1), 'f4'), z], 1)
        amounts = h @ self.b.astype('f4')
        return amounts[:, :-1], amounts[:, -1], h, 1 - z * z

    def linear(self, fx, fy, v):
        """The part that is linear in the table entries: for the start values"""
        t, x, direction, o, *_ = v
        t = t.astype('f4') / 219
        mean = t.mean(1, keepdims=True)
        t -= mean
        amounts = self.network(x)[0] * np.stack([f(*direction.T) for _, f in TERMS], 1)
        seen = {k: t @ reads(fx, fy)[k] for k in {k for k, _ in TERMS}}
        return np.concatenate([seen[k] * amounts[:, [i]] for i, (k, _) in enumerate(TERMS)], 1), o - mean[:, 0]

    def output(self, fx, fy, v, derivatives):
        """output - mean, original - mean, and the derivatives of the output for all parameters"""
        t, x, direction, o, *_ = v
        nearest = t[:, CENTRE].astype('f4') / 219
        t = t.astype('f4') / 219
        mean = t.mean(1, keepdims=True)
        t -= mean
        seen = {k: t @ reads(fx, fy)[k] for k in {k for k, _ in TERMS}}
        amounts, back, h, slope = self.network(x)
        factor = np.stack([f(*direction.T) for _, f in TERMS], 1)
        amounts = amounts * factor
        parts = np.stack([seen[k] @ self.tables[i].astype('f4') for i, (k, _) in enumerate(TERMS)], 1)
        out = (parts * amounts).sum(1)
        # Anti-ringing, as in the shader: what goes past the 2x2 nearest pixels is taken back, all of it where they are dark
        nearest = nearest - mean
        lo, hi = nearest.min(1), nearest.max(1)
        past = out - np.clip(out, lo, hi)
        bright = np.clip((hi + mean[:, 0] - 16 / 219 - .03) / .12, 0, 1)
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
            + [seen[k] * (amounts[:, [i]] * passed) for i, (k, _) in enumerate(TERMS)], 1)


def error(kernel, samples):
    total = 0
    for fx, fy, v in samples.chunks():
        out, target, _ = kernel.output(fx, fy, v, False)
        total += float((v[5] * (target + v[4] - out) ** 2).sum(dtype=float))
    return total


def equations(kernel, samples, start=False):
    """Normal equations of one step, or of the tables alone, and the error"""
    aa = ab = total = 0
    for fx, fy, v in samples.chunks():
        if start:
            j, rest = kernel.linear(fx, fy, v)
            rest = rest + v[4]
        else:
            out, target, j = kernel.output(fx, fy, v, True)
            rest = target + v[4] - out
        w = np.sqrt(v[5])[:, None]
        j *= w
        rest = rest * w[:, 0]
        aa, ab = aa + (j.T @ j).astype(float), ab + (j.T @ rest).astype(float)
        total += float((rest.astype(float) ** 2).sum())
    return aa, ab, total


def fit(progress, seconds):
    """Stops after some seconds, and goes on from the progress file when it is run again"""
    began, samples = time.time(), Samples()
    if progress.exists():
        z = np.load(progress)
        kernel, damping, errors, done = Kernel(), float(z['damping']), list(z['errors']), bool(z['done'])
        kernel.set(z['parameters'])
    else:
        kernel, damping, errors, done = Kernel(), 1e-2, [], False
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
        print(f'step {len(errors)}: error {now:.6f}, {time.time() - began:.0f} s', flush=True)
        if not done and time.time() - began > seconds:
            raise SystemExit('more to do, run it again')
    return kernel
