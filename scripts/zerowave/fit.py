# SPDX-License-Identifier: MIT
"""Makes the numbers in ZeroWave43.glsl (and fast 4x4 variants): weight tables and the small mixing network.

    python fit.py samples [--gameplay]         clips -> samples of the training pictures (needs NVIDIA NVENC)
    python fit.py fit [--arch ...] [--profile ...]  samples -> solution.json (2-3 minutes on CPU)
    python fit.py shader out.glsl [--solution ...]  solution.json -> libplacebo GLSL shader
    python fit.py selftest                     quick offline sanity check (no downloads, no training)

samples and fit can be stopped and started again; --seconds stops them after that time.
"""
import argparse
import os
import pathlib
import re

os.environ['OPENBLAS_NUM_THREADS'] = '4'  # another number adds up in another order: the last digits of the result change
import numpy as np

from common import SHADERS, WORK
from model import ARCHS, PROFILES, Kernel, fit
from samples import ENTRIES, SIZE, make_all

HERE = pathlib.Path(__file__).resolve().parent
SHADER, SOLUTION = SHADERS / 'ZeroWave43.glsl', HERE / 'solution.json'


def to_half(table):
    """Half floats, rounded towards zero: that is what the GPU made of a 32-bit table"""
    full = table.astype('<f4')
    half = full.astype('<f2')
    bits = half.view('<u2')
    bits[abs(half.astype('<f4')) > abs(full)] -= 1
    return half


def numbers(kernel):
    """Name in the shader -> its values"""
    tables = []
    for (kind, _), entries in zip(kernel.terms, kernel.tables):
        t = np.zeros((SIZE, SIZE))  # row |dy|, column |dx|
        for (small, large), v in zip(ENTRIES[kind], entries):
            t[large, small], t[small, large] = v, -v if kind in 'aeAE' else v
        tables.append(t)
    # Half floats are most exact close to 1, so each table is stored with 1 as its largest value
    largest = np.array([max(abs(t).max(), 1e-12) for t in tables])
    tables = [t / m for t, m in zip(tables, largest)]
    n_terms = len(tables)
    b = kernel.b.copy()
    b[:, :n_terms] *= largest
    one, energy, detail, clear, c2, c4, c6, line, corner, bright = kernel.a
    u = np.stack([energy / 4 - detail, detail, c2 / 4, c4 / 4])
    v = np.stack([c6 / 4, line / 4, corner / 4, 2 * clear])
    first = one + 2 * (energy + c2 + c4 + c6 + line + corner) - clear + bright * (32 / 219 - 1)
    out = {'ZW_K': np.stack(tables[:4], -1)}
    if n_terms > 4:
        out['ZW_K1'] = np.stack(tables[4:8], -1)
    else:
        out['ZW_K1'] = np.zeros((SIZE, SIZE, 4))
    for i, h in enumerate((slice(0, 4), slice(4, 8))):
        out |= {f'U{i}': u[:, h], f'V{i}': v[:, h], f'M{i}': 2 * bright[h], f'C{i}': first[h]}
    out |= {'P0': b[0, :4], 'Q0': b[1:5, :4], 'R0': b[5:9, :4]}
    if n_terms > 4:
        out |= {'P1': b[0, 4:8], 'Q1': b[1:5, 4:8], 'R1': b[5:9, 4:8]}
    else:
        out |= {'P1': np.zeros(4), 'Q1': np.zeros((4, 4)), 'R1': np.zeros((4, 4))}
    return out | {'B0': b[1:5, n_terms], 'B1': b[5:9, n_terms], 'B2': b[0, n_terms]}


def literal(a):
    """GLSL for a number, a vec4 or a mat4 (one row of the array is one column of the matrix)"""
    if a.ndim == 2:
        return 'mat4(' + ', '.join(literal(c)[5:-1] for c in a) + ')'
    if a.ndim == 1:
        return 'vec4(' + ', '.join(literal(x) for x in a) + ')'
    text = f'{a:.7g}'
    return text if '.' in text or 'e' in text else text + '.0'


def _patch_shader_architecture(text, arch, profile):
    """Rewrites pass 3's tap loop for 4x4 architectures and applies the dark-edge anti-ringing fix for ps5_gameplay."""
    if PROFILES[profile]['dark_ref'] == 'lo':
        old_ar = '\tr = mix(r, clamp(r, lo, hi), mix(1.0, back, smoothstep(0.03, 0.15, hi)));'
        new_ar = '\tr = mix(r, clamp(r, lo, hi), mix(1.0, back, smoothstep(0.03, 0.15, lo)));'
        if old_ar not in text:
            raise SystemExit('Could not locate anti-ringing line in ZeroWave43.glsl')
        text = text.replace(old_ar, new_ar, 1)

    if arch == 'full6x6':
        return text

    # Replace 6x6 9-gather fetch block with a 4x4 4-gather fetch block (2.25x fewer source gathers!)
    old_fetch = (
        '\t// The 6x6 nearest source pixels, and of those the 4x4 nearest: mid and the ring r0, r1, r2 around it\n'
        '\tvec4 q0 = QUAD(vec2(-2.0, -2.0)), q1 = QUAD(vec2(0.0, -2.0)), q2 = QUAD(vec2(2.0, -2.0));\n'
        '\tvec4 q3 = QUAD(vec2(-2.0,  0.0)), mid = QUAD(vec2(0.0,  0.0)), q5 = QUAD(vec2(2.0,  0.0));\n'
        '\tvec4 q6 = QUAD(vec2(-2.0,  2.0)), q7 = QUAD(vec2(0.0,  2.0)), q8 = QUAD(vec2(2.0,  2.0));\n'
        '\tvec4 r0 = vec4(q0.w, q1.zw, q2.z), r1 = vec4(q3.yw, q5.xz), r2 = vec4(q6.y, q7.xy, q8.x);\n'
        '\n'
        '\t// Smallest and largest of the 2x2 (lo, hi), 4x4 and 6x6 nearest pixels\n'
        '#define MIN4(v) min(min(v.x, v.y), min(v.z, v.w))\n'
        '#define MAX4(v) max(max(v.x, v.y), max(v.z, v.w))\n'
        '\tfloat lo = MIN4(mid), hi = MAX4(mid);\n'
        '\tvec4 mn = min(min(r0, r1), min(r2, mid)), mx = max(max(r0, r1), max(r2, mid));\n'
        '\tfloat lo4 = MIN4(mn), hi4 = MAX4(mx);\n'
        '\tmn = min(min(min(mn, q0), min(q1, q2)), min(min(q3, q5), min(min(q6, q7), q8)));\n'
        '\tmx = max(max(max(mx, q0), max(q1, q2)), max(max(q3, q5), max(max(q6, q7), q8)));\n'
        '\tfloat lo6 = MIN4(mn), hi6 = MAX4(mx);'
    )
    new_fetch = (
        '\t// Fast 4x4 neighbourhood via 4 hardware gathers (2.25x fewer gathers than 6x6)\n'
        '\tvec4 g0 = QUAD(vec2(-1.0, -1.0)), g1 = QUAD(vec2(1.0, -1.0));\n'
        '\tvec4 g2 = QUAD(vec2(-1.0,  1.0)), g3 = QUAD(vec2(1.0,  1.0));\n'
        '\tvec4 mid = vec4(g0.w, g1.z, g2.y, g3.x);\n'
        '\tvec4 r0 = vec4(g0.xy, g1.xy), r1 = vec4(g0.z, g2.x, g1.w, g3.y), r2 = vec4(g2.zw, g3.zw);\n'
        '\n'
        '\t// Smallest and largest of the 2x2 (lo, hi) and 4x4 nearest pixels\n'
        '#define MIN4(v) min(min(v.x, v.y), min(v.z, v.w))\n'
        '#define MAX4(v) max(max(v.x, v.y), max(v.z, v.w))\n'
        '\tfloat lo = MIN4(mid), hi = MAX4(mid);\n'
        '\tvec4 mn = min(min(g0, g1), min(g2, g3)), mx = max(max(g0, g1), max(g2, g3));\n'
        '\tfloat lo4 = MIN4(mn), hi4 = MAX4(mx);\n'
        '\tfloat lo6 = lo4, hi6 = hi4;'
    )
    if old_fetch not in text:
        raise SystemExit('Could not locate 6x6 fetch block in ZeroWave43.glsl')
    text = text.replace(old_fetch, new_fetch, 1)

    old_conv = (
        '\t// w: the weights of four source pixels. BLOCK adds 2x2 pixels with the first tables, NEAR + ADD four of the 4x4 nearest with\n'
        '\t// the second. The f are 0 to 1, so the 6x6 pixels lie at -2 to 3.\n'
        '\tfloat mean = 0.0, wsum = 0.0, sum = 0.0;\n'
        '\tvec4 w;\n'
        '#define WEIGHT(K, k, dx, dy) dot(textureLod(K, abs(vec2(dx, dy)) / 3.0, 0.0), k * vec4(1.0, 1.0, sign((dx) * (dy)), 1.0))\n'
        '#define ADD(q) wsum += dot(w, vec4(1.0)); sum += dot(q, w);\n'
        '#define BLOCK(q, X, Y) \\\n'
        '\tw = vec4(WEIGHT(ZW_K, k0, X - f.x, Y - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y - f.y), \\\n'
        '\t\tWEIGHT(ZW_K, k0, X - f.x, Y + 1.0 - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y + 1.0 - f.y)); \\\n'
        '\tmean += dot(q, vec4(1.0)); ADD(q)\n'
        '\tBLOCK(q0, -2.0, -2.0) BLOCK(q1,  0.0, -2.0) BLOCK(q2, 2.0, -2.0)\n'
        '\tBLOCK(q3, -2.0,  0.0) BLOCK(mid, 0.0,  0.0) BLOCK(q5, 2.0,  0.0)\n'
        '\tBLOCK(q6, -2.0,  2.0) BLOCK(q7,  0.0,  2.0) BLOCK(q8, 2.0,  2.0)\n'
        '#define NEAR(x0, y0, x1, y1, x2, y2, x3, y3) w = vec4(WEIGHT(ZW_K1, k1, x0 - f.x, y0 - f.y), WEIGHT(ZW_K1, k1, x1 - f.x, y1 - f.y), \\\n'
        '\tWEIGHT(ZW_K1, k1, x2 - f.x, y2 - f.y), WEIGHT(ZW_K1, k1, x3 - f.x, y3 - f.y));\n'
        '\tNEAR(-1.0, -1.0, 0.0, -1.0, 1.0, -1.0, 2.0, -1.0) ADD(r0)\n'
        '\tNEAR(-1.0,  0.0, -1.0, 1.0, 2.0,  0.0, 2.0,  1.0) ADD(r1)\n'
        '\tNEAR(-1.0,  2.0, 0.0,  2.0, 1.0,  2.0, 2.0,  2.0) ADD(r2)\n'
        '\tNEAR( 0.0,  0.0, 1.0,  0.0, 0.0,  1.0, 1.0,  1.0) ADD(mid)\n'
        '\tfloat r = sum + (1.0 - wsum) * mean / 36.0;'
    )
    if arch == 'fast4x4':
        new_conv = (
            '\t// Fast 4x4 steerable kernel (16 LUT fetches total, ~3x fewer than 6x6)\n'
            '\tfloat mean = dot(g0 + g1 + g2 + g3, vec4(1.0)), wsum = 0.0, sum = 0.0;\n'
            '\tvec4 w;\n'
            '#define WEIGHT(K, k, dx, dy) dot(textureLod(K, abs(vec2(dx, dy)) / 3.0, 0.0), k * vec4(1.0, 1.0, sign((dx) * (dy)), 1.0))\n'
            '#define ADD(q) wsum += dot(w, vec4(1.0)); sum += dot(q, w);\n'
            '#define BLOCK4(q, X, Y) \\\n'
            '\tw = vec4(WEIGHT(ZW_K, k0, X - f.x, Y - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y - f.y), \\\n'
            '\t\tWEIGHT(ZW_K, k0, X - f.x, Y + 1.0 - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y + 1.0 - f.y)); \\\n'
            '\tADD(q)\n'
            '\tBLOCK4(g0, -1.0, -1.0) BLOCK4(g1, 1.0, -1.0)\n'
            '\tBLOCK4(g2, -1.0,  1.0) BLOCK4(g3, 1.0,  1.0)\n'
            '\tfloat r = sum + (1.0 - wsum) * mean / 16.0;'
        )
    else:  # balanced4x4
        new_conv = (
            '\t// Balanced 4x4 steerable kernel (32 LUT fetches, 8 terms)\n'
            '\tfloat mean = dot(g0 + g1 + g2 + g3, vec4(1.0)), wsum = 0.0, sum = 0.0;\n'
            '\tvec4 w;\n'
            '#define WEIGHT(K, k, dx, dy) dot(textureLod(K, abs(vec2(dx, dy)) / 3.0, 0.0), k * vec4(1.0, 1.0, sign((dx) * (dy)), 1.0))\n'
            '#define ADD(q) wsum += dot(w, vec4(1.0)); sum += dot(q, w);\n'
            '#define BLOCK4(K, k, q, X, Y) \\\n'
            '\tw = vec4(WEIGHT(K, k, X - f.x, Y - f.y), WEIGHT(K, k, X + 1.0 - f.x, Y - f.y), \\\n'
            '\t\tWEIGHT(K, k, X - f.x, Y + 1.0 - f.y), WEIGHT(K, k, X + 1.0 - f.x, Y + 1.0 - f.y)); \\\n'
            '\tADD(q)\n'
            '\tBLOCK4(ZW_K,  k0, g0, -1.0, -1.0) BLOCK4(ZW_K,  k0, g1, 1.0, -1.0)\n'
            '\tBLOCK4(ZW_K,  k0, g2, -1.0,  1.0) BLOCK4(ZW_K,  k0, g3, 1.0,  1.0)\n'
            '\tBLOCK4(ZW_K1, k1, g0, -1.0, -1.0) BLOCK4(ZW_K1, k1, g1, 1.0, -1.0)\n'
            '\tBLOCK4(ZW_K1, k1, g2, -1.0,  1.0) BLOCK4(ZW_K1, k1, g3, 1.0,  1.0)\n'
            '\tfloat r = sum + (1.0 - wsum) * mean / 16.0;'
        )
    if old_conv not in text:
        raise SystemExit('Could not locate 6x6 convolution block in ZeroWave43.glsl')
    return text.replace(old_conv, new_conv, 1)


def write_shader(path, kernel, blank):
    text = _patch_shader_architecture(SHADER.read_text(encoding='utf-8'), kernel.arch, kernel.profile)
    for name, a in numbers(kernel).items():
        a = a * 0 if blank else a
        if name.startswith('ZW_'):
            pattern, new = rf'(//!TEXTURE {name}\n(?://!.*\n)+)[0-9a-f]+\n', to_half(a).tobytes().hex() + '\n'
        else:
            pattern, new = rf'(\tconst \w+ {name} = ).*;\n', literal(a) + ';\n'
        text, n = re.subn(pattern, lambda m: m[1] + new, text)
        if n != 1:
            raise SystemExit(f'{SHADER.name} has {n} places for {name}')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def selftest():
    """Offline sanity check of all architectures and shader emitters (zero downloads, zero training)."""
    import tempfile
    for arch in ARCHS:
        for profile in PROFILES:
            k = Kernel(arch=arch, profile=profile)
            k.tables = [np.zeros(len(ENTRIES[kind])) for kind, _ in k.terms]
            with tempfile.NamedTemporaryFile(suffix='.glsl', delete=False) as tf:
                tmp = pathlib.Path(tf.name)
            try:
                write_shader(tmp, k, blank=False)
                out = tmp.read_text(encoding='utf-8')
                assert '//!HOOK SCALED' in out and '//!TEXTURE ZW_K' in out
                if profile == 'ps5_gameplay':
                    assert 'smoothstep(0.03, 0.15, lo)' in out
                if arch != 'full6x6':
                    assert 'mean / 16.0;' in out
                else:
                    assert 'mean / 36.0;' in out
            finally:
                tmp.unlink(missing_ok=True)
    # Also verify shipped solution.json reproduces ZeroWave43.glsl byte-for-byte
    with tempfile.NamedTemporaryFile(suffix='.glsl', delete=False) as tf:
        tmp = pathlib.Path(tf.name)
    try:
        write_shader(tmp, Kernel.load(SOLUTION), blank=False)
        assert tmp.read_bytes() == SHADER.read_bytes(), 'shipped solution.json no longer reproduces ZeroWave43.glsl'
    finally:
        tmp.unlink(missing_ok=True)
    print('PASS  zerowave fit/shader selftest (full6x6, balanced4x4, fast4x4 x default, ps5_gameplay + byte-exact check)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['samples', 'fit', 'shader', 'selftest'])
    parser.add_argument('output', nargs='?', help='for shader')
    parser.add_argument('--blank', action='store_true', help='for shader')
    parser.add_argument('--seconds', type=float, default=float('inf'), help='for samples and fit')
    parser.add_argument('--solution', type=pathlib.Path, default=SOLUTION)
    parser.add_argument('--arch', choices=list(ARCHS), default='full6x6', help='kernel architecture for fit')
    parser.add_argument('--profile', choices=list(PROFILES), default='default', help='training profile for fit')
    parser.add_argument('--gameplay', action='store_true', help='include custom_clips/ and motion_taa source')
    args = parser.parse_args()
    if args.command == 'selftest':
        selftest()
    elif args.command == 'samples':
        make_all(args.seconds, include_custom=args.gameplay, include_motion_taa=args.gameplay)
    elif args.command == 'fit':
        suffix = '' if (args.arch == 'full6x6' and args.profile == 'default') else f'_{args.arch}_{args.profile}'
        prog = WORK / f'samples/progress{suffix}.npz'
        fit(prog, args.seconds, arch=args.arch, profile=args.profile,
            include_custom=args.gameplay or args.profile == 'ps5_gameplay',
            include_motion_taa=args.gameplay or args.profile == 'ps5_gameplay').save(args.solution)
    elif not args.output:
        parser.error('shader needs a file to write')
    else:
        write_shader(args.output, Kernel.load(args.solution), args.blank)
