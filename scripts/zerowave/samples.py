# SPDX-License-Identifier: MIT
"""Step 1 of fit.py: from the clips to random samples in memory.

One sample is the 6x6 source pixels around an output pixel, what pass 2 of the shader measures there, the original pixel and its
fine detail. One file for each picture set (clip, way of scaling down, bit rate, height) goes to the work folder.
"""
import functools
import time
import zlib

import numpy as np
from scipy.ndimage import convolve1d, gaussian_filter

from common import (FRAME_BYTES, GAMEPLAY_EXTRA_SCENES, GAMEPLAY_MOTION_CLIPS, GAMEPLAY_SOURCES, H, SOURCES,
                    TRAINING, URL, W, WORK, Y4M_HEADER, _download, clips, custom_clips, fetch,
                    fetch_gameplay_extras, make_source, reference_filter, run)

FILMS = ('pedestrian_area', 'tractor', 'rush_hour')  # grainy camera films, not the one accept.py uses
# bit rate, height of the small picture -> weight. 810 is 1080p to 1440p, 540 is 1080p to 4K.
GAME_RATES = {('50', 810): 1.0, ('raw', 810): 0.5, ('20', 810): 1.0, ('10', 810): 0.5,
              ('50', 540): 0.7, ('raw', 540): 0.35, ('20', 540): 0.5}
FILM_RATES = {rate: 0.2 * GAME_RATES[rate] for rate in (('50', 810), ('20', 810), ('50', 540))}
FRAMES = (6, 20, 34)
CUSTOM_FRAMES = (15, 45, 75, 105, 135, 165)  # up to 6 frames across user PS5 gameplay clips (e.g. GTA, Ace Combat)
PER_POSITION = 1024     # pixels for each frame and each of the 4x4 output positions; the error of a plain kernel comes from these
KEPT = 2000             # of those 49152 pixels, about this many go into the fit
RANGE = 255 / 219       # limited to full range
SIZE, TAPS = 12, 6      # table entries on a side, source pixels on a side
FLAT = 2.17e-3          # gradient energy that counts as flat, as in the shader
ROW = np.dtype([('t', 'u1', TAPS * TAPS), ('xx', 'f4'), ('yy', 'f4'), ('xy', 'f4'), ('lap', 'f4'), ('fx', 'f4'), ('fy', 'f4'),
                ('o', 'f4'), ('d', 'f4')])


def sets(include_custom=False, include_motion_taa=False):
    """(name, clip file, source, bit rate, height, weight) of all picture sets"""
    sources = GAMEPLAY_SOURCES if include_motion_taa else SOURCES
    groups = [(GAME_RATES, clips('training'), 1.0),
              (FILM_RATES, {f'cam_{n}': f'clips/cam_{n}.y4m' for n in FILMS}, 1.0)]
    if include_motion_taa:
        groups.append((GAME_RATES, {n: f'clips/{n}.y4m' for n in GAMEPLAY_EXTRA_SCENES}, 1.25))
        groups.append((GAME_RATES, {n: f'clips/{n}.y4m' for n in GAMEPLAY_MOTION_CLIPS}, 0.85))
    if include_custom:
        user_clips = custom_clips()
        if user_clips:
            groups.append((GAME_RATES, user_clips, 2.0))
    out = [(f'{name}_{source}_{rate}_{height}', path, source, rate, height, weight * group_weight)
           for rates, used, group_weight in groups
           for (rate, height), weight in rates.items() for name, path in used.items() for source in sources]
    return sorted(out, key=lambda s: s[0].lower())


# ---- the table: which entries a source pixel reads, as the GPU does it (linear between the entries, clamped at the edge) ----
# Kinds of tables: s stays the same when x and y are swapped, a changes sign, d is s with sign(dx*dy), e is a with sign(dx*dy).
# Capital letters are the same for the second table, which only reaches the 4x4 nearest source pixels (0 from |d| = 1.875).
ENTRIES = {k: [(i, j) for i in range(SIZE) for j in range(i, SIZE) if not (k in 'ae' and i == j)] for k in 'sade'}
ENTRIES.update({k.upper(): [e for e in ENTRIES[k] if e[1] <= 6] for k in 'sade'})


@functools.lru_cache(None)
def reads(fx, fy):
    """kind -> matrix (36 source pixels, entries) for an output pixel fx, fy after a source pixel"""
    maps = {k: np.zeros((TAPS * TAPS, len(ENTRIES[k])), 'f4') for k in ENTRIES}

    def axis(f, i):
        d = i - 2 - f
        u = min(max(abs(d) * 4 - .5, 0), SIZE - 1)
        a = min(int(u), SIZE - 2)
        return d, [(a, 1 - (u - a)), (a + 1, u - a)]
    for j in range(TAPS):
        for i in range(TAPS):
            (dx, columns), (dy, rows) = axis(fx, i), axis(fy, j)
            for x, wx in columns:
                for y, wy in rows:
                    for k, entries in ENTRIES.items():
                        entry = (min(x, y), max(x, y))
                        if entry in entries:
                            maps[k][j * TAPS + i, entries.index(entry)] += (
                                wx * wy * (-1 if k in 'aeAE' and x > y else 1) * (np.sign(dx * dy) if k in 'deDE' else 1))
    return maps


def by_position(rows):
    """(fx, fy, which rows) for each position between the source pixels"""
    key = (np.round(rows['fx'] * 8) * 8 + np.round(rows['fy'] * 8)).astype(int)
    for k in np.unique(key):
        yield k // 8 / 8, k % 8 / 8, key == k


# ---- the pictures ----

def pictures(path, height, bits, vf, frame_indices=FRAMES):
    choose = 'select=' + '+'.join(f'eq(n\\,{n})' for n in frame_indices)
    width = height * 16 // 9
    scale_ref = f'scale={width}:{height}:flags=lanczos+accurate_rnd,' if height == H else ''
    r = run(['-v', 'error', '-threads', '2', '-i', path, '-vf', f'{choose},{scale_ref}{vf},extractplanes=y',
             '-fps_mode', 'passthrough', '-f', 'rawvideo', '-'])
    raw = np.frombuffer(r.stdout, '<u2' if bits == 10 else 'u1')
    count = len(raw) // (height * width)
    if count == 0:
        raise SystemExit(f'{path}: no frames extracted for indices {frame_indices}')
    return raw[:count * height * width].reshape(count, height, width)


def pass2(y):
    """What pass 2 of the shader stores: smoothed products of the gradients, and the energy of the second differences"""
    def both(a, k):
        return convolve1d(a, np.array(k, a.dtype), 1, mode='nearest'), convolve1d(a, np.array(k, a.dtype), 0, mode='nearest')

    def smooth(a):
        k = np.array([.25, .5, .25], a.dtype)
        return convolve1d(convolve1d(a, k, 0, mode='nearest'), k, 1, mode='nearest')
    (gx, gy), (dxx, dyy) = both(y, [1, 0, -1]), both(y, [1, -2, 1])
    return [smooth(gx * gx), smooth(gy * gy), smooth(gx * gy), smooth((dxx + dyy) ** 2)]


def sample(small, original, seed):
    rng, out = np.random.default_rng(seed), []
    for s, o in zip(small, original):
        o = o.astype('f4') / 1020 * RANGE
        detail = o - gaussian_filter(o, 1., mode='nearest')
        maps, padded, (sh, sw) = pass2(s.astype('f4') / 255 * RANGE), np.pad(s, 8, mode='edge'), s.shape
        for position in range(16):
            py, px = divmod(position, 4)
            pick = rng.choice((W // 4) * (H // 4), PER_POSITION, replace=False)
            x0, y0 = pick % (W // 4) * 4 + px, pick // (W // 4) * 4 + py
            sx, sy = (x0 + .5) * sw / W - .5, (y0 + .5) * sh / H - .5
            ix, iy = np.floor(sx).astype(int), np.floor(sy).astype(int)
            fx, fy = (sx - ix).astype('f4'), (sy - iy).astype('f4')
            x, x1, y, y1 = (np.clip(v, 0, m - 1) for v, m in ((ix, sw), (ix + 1, sw), (iy, sh), (iy + 1, sh)))
            r = np.empty(PER_POSITION, ROW)
            r['t'] = np.stack([padded[iy + 6 + j, ix + 6 + i] for j in range(TAPS) for i in range(TAPS)], 1)
            for name, a in zip(('xx', 'yy', 'xy', 'lap'), maps):  # bilinear, as the shader reads pass 2
                r[name] = (a[y, x] * (1 - fx) + a[y, x1] * fx) * (1 - fy) + (a[y1, x] * (1 - fx) + a[y1, x1] * fx) * fy
            r['fx'], r['fy'], r['o'], r['d'] = sx - ix, sy - iy, o[y0, x0], detail[y0, x0]
            out.append(r)
    return np.concatenate(out)


def plain_error(rows):
    """What a plain kernel (one symmetric table) leaves on this picture set. Sets count with 1 / this, so that hard clips do not
    decide alone."""
    n = len(ENTRIES['s'])
    a, count = np.zeros((n + 2, n + 2)), 0
    for fx, fy, q in by_position(rows):
        r = rows[q]
        t = r['t'].astype('f4') / 219
        mean = t.mean(1, keepdims=True)
        t -= mean
        x = np.concatenate([(t @ reads(fx, fy)['s']) * np.ones((len(r), 1), 'f4'), (r['o'] - mean[:, 0])[:, None], r['d'][:, None]], 1)
        a += x.T @ x
        count += len(x)
    a /= count
    aa, ab = a[:-2, :-2], a[:-2, -2]
    x = np.linalg.solve(aa + np.eye(n) * 2e-5 * np.trace(aa) / n, ab)
    return a[-2, -2] - 2 * x @ ab + x @ aa @ x


def thin_out(rows, seed):
    """About KEPT rows, more of them on detail. p is how likely a row was kept: it counts 1/p in the fit."""
    e = np.sqrt(rows['xx'] + rows['yy'] + rows['lap'] * .3) + .004
    p = e / e.mean() * KEPT / len(rows)
    for _ in range(20):
        p = np.minimum(p, 1)
        p *= KEPT / p.sum()
    p = np.minimum(p, 1)
    keep = np.random.default_rng(seed).random(len(rows)) < p
    return rows[keep], p[keep]


def sample_file(name):
    return WORK / f'samples/{name}.npz'


def fetch_films():
    for n in FILMS:
        out = WORK / f'clips/cam_{n}.y4m'
        if out.exists():
            continue
        url = f'{URL}y4m/{n}_1080p25.y4m'
        start = _download(url, 0, 200).index(b'\n') + 1
        with open(out.with_suffix('.part'), 'wb') as f:
            f.write(Y4M_HEADER)
            for i in range(100, 140, 8):
                data = _download(url, start + i * FRAME_BYTES, 8 * FRAME_BYTES)
                if not data.startswith(b'FRAME\n'):
                    raise SystemExit(f'{n}: the file on the server is not laid out as expected')
                f.write(data)
        out.with_suffix('.part').replace(out)
        print('fetched', out.name, flush=True)


def make(name, path, source, rate, height):
    is_custom = name.startswith('custom_')
    frame_indices = CUSTOM_FRAMES if is_custom else FRAMES
    original = pictures(path, H, 10, reference_filter(source), frame_indices)
    stem = name[:-len(f'_{source}_{rate}_{height}')]
    expected_source = WORK / f'sources/{stem}_{source}_{rate}_{height}.mkv'
    had = expected_source.exists()
    file = make_source(path, source, rate, height, stem=stem)
    small = pictures(file, height, 8, 'format=yuv420p', frame_indices[:len(original)])
    if rate == 'raw' and not had:
        (WORK / file).unlink()  # large, and quick to make again
    n = min(len(small), len(original))
    rows = sample(small[:n], original[:n], zlib.crc32(name.encode()))
    kept, p = thin_out(rows, zlib.crc32(f's_{name}'.encode()))
    return dict(rows=kept, p=p, total=len(rows), error=plain_error(rows))


def make_all(seconds, include_custom=False, include_motion_taa=False):
    """Can be stopped and started again"""
    fetch('training')
    fetch_films()
    if include_motion_taa:
        fetch_gameplay_extras()
    (WORK / 'samples').mkdir(exist_ok=True)
    start = time.time()
    for name, path, source, rate, height, _ in sets(include_custom=include_custom, include_motion_taa=include_motion_taa):
        out = sample_file(name)
        if out.exists():
            continue
        if time.time() - start > seconds:
            raise SystemExit('more to do, run it again')
        with open(out.with_suffix('.part'), 'wb') as f:
            np.savez(f, **make(name, path, source, rate, height))
        out.with_suffix('.part').replace(out)
        print(out.name, flush=True)
    print('all samples are there')
