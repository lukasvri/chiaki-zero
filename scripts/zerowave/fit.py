# SPDX-License-Identifier: MIT
"""Makes the numbers in ZeroWave43.glsl: two weight tables and the small network that mixes them. See README.md.

    python fit.py samples           clips -> samples of the training pictures (work folder; needs an NVIDIA GPU for the coding)
    python fit.py fit               samples -> solution.json, two to three minutes
    python fit.py shader out.glsl   solution.json -> the shader. Everything but the numbers comes from ZeroWave43.glsl.
    python fit.py shader out.glsl --blank    the same with every number 0, to prove that they all come from solution.json

samples and fit can be stopped and started again; --seconds stops them after that time.
samples.py describes the pictures, model.py the kernel. The strength rule, the colours and the HDR part (ZW_PQ) are written by hand.
"""
import argparse
import os
import pathlib
import re

os.environ['OPENBLAS_NUM_THREADS'] = '4'  # another number adds up in another order: the last digits of the result change
import numpy as np

from common import SHADERS, WORK
from model import TERMS, Kernel, fit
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
    for (kind, _), entries in zip(TERMS, kernel.tables):
        t = np.zeros((SIZE, SIZE))  # row |dy|, column |dx|
        for (small, large), v in zip(ENTRIES[kind], entries):
            t[large, small], t[small, large] = v, -v if kind in 'aeAE' else v
        tables.append(t)
    # Half floats are most exact close to 1, so each table is stored with 1 as its largest value
    largest = np.array([abs(t).max() for t in tables])
    tables = [t / m for t, m in zip(tables, largest)]
    b = kernel.b.copy()
    b[:, :8] *= largest
    # The network was fitted on scaled measurements (model.py). The shader uses plain ones: u = log2 of gradient energy, energy of
    # the second differences, contrast^2 in 2x2 and 4x4; v = log2 of contrast^2 in 6x6, line^2, corner^2, and the length of dir;
    # m = mean of the 2x2 nearest pixels in full range (the samples have black at 16/219).
    one, energy, detail, clear, c2, c4, c6, line, corner, bright = kernel.a
    u = np.stack([energy / 4 - detail, detail, c2 / 4, c4 / 4])
    v = np.stack([c6 / 4, line / 4, corner / 4, 2 * clear])
    first = one + 2 * (energy + c2 + c4 + c6 + line + corner) - clear + bright * (32 / 219 - 1)
    out = {'ZW_K': np.stack(tables[:4], -1), 'ZW_K1': np.stack(tables[4:], -1)}
    for i, h in enumerate((slice(0, 4), slice(4, 8))):
        out |= {f'U{i}': u[:, h], f'V{i}': v[:, h], f'M{i}': 2 * bright[h], f'C{i}': first[h]}
    for i, k in enumerate((slice(0, 4), slice(4, 8))):
        out |= {f'P{i}': b[0, k], f'Q{i}': b[1:5, k], f'R{i}': b[5:9, k]}
    return out | {'B0': b[1:5, 8], 'B1': b[5:9, 8], 'B2': b[0, 8]}


def literal(a):
    """GLSL for a number, a vec4 or a mat4 (one row of the array is one column of the matrix)"""
    if a.ndim == 2:
        return 'mat4(' + ', '.join(literal(c)[5:-1] for c in a) + ')'
    if a.ndim == 1:
        return 'vec4(' + ', '.join(literal(x) for x in a) + ')'
    text = f'{a:.7g}'
    return text if '.' in text or 'e' in text else text + '.0'


def write_shader(path, kernel, blank):
    text = SHADER.read_text(encoding='utf-8')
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


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['samples', 'fit', 'shader'])
    parser.add_argument('output', nargs='?', help='for shader')
    parser.add_argument('--blank', action='store_true', help='for shader')
    parser.add_argument('--seconds', type=float, default=float('inf'), help='for samples and fit')
    parser.add_argument('--solution', type=pathlib.Path, default=SOLUTION)
    args = parser.parse_args()
    if args.command == 'samples':
        make_all(args.seconds)
    elif args.command == 'fit':
        fit(WORK / 'samples/progress.npz', args.seconds).save(args.solution)
    elif not args.output:
        parser.error('shader needs a file to write')
    else:
        write_shader(args.output, Kernel.load(args.solution), args.blank)
