# SPDX-License-Identifier: MIT
"""Compares upscaling shaders with the original full-size picture. See README.md.

    python compare.py quality old=old.glsl new=../../gui/res/shaders/ZeroWave43.glsl [--clips fresh] [--mbps 50 raw]
    python compare.py halo old=old.glsl new=../../gui/res/shaders/ZeroWave43.glsl [--clips fresh] [--mbps 50 raw]
    python compare.py gpu new=../../gui/res/shaders/ZeroWave43.glsl [--size 2560x1440]
    python compare.py crops new=../../gui/res/shaders/ZeroWave43.glsl --at BBB,800,500 --at GTAV,960,540 --output crops.png

quality prints PSNR of the luma in dB / VMAF NEG / PSNR of the colours in dB, for each way the picture was made smaller, first
as they are and then as the difference to the first shader. "none" is always there: Lanczos scaling as in Best, without a
detail filter.
halo prints how many of the black pixels close to something bright became visibly grey (more than 4 of 255 steps).
crops shows the original, "none" and each shader next to each other, enlarged 4 times, one row for each --at clip,x,y.
"""
import argparse
import hashlib
import json
import pathlib
import re

import numpy as np
from scipy.ndimage import maximum_filter

from common import SOURCES, TAGS, W, H, WORK, clips, fetch, make_source, reference_filter, run, shader_with_sharpness


def upscale(shader, width=W, height=H, pixels='yuv420p10le'):
    """The scaler of the Best preset, with the shader as its detail filter"""
    return (f'libplacebo=w={width}:h={height}:upscaler=lanczos:antiringing=0.65:format={pixels}:dithering=none'
            + (':colorspace=bt709:range=tv' if pixels.startswith('yuv') else '')
            + (f':custom_shader_path={shader}' if shader else ''))


class Scores:
    """Finished measurements are kept, so a stopped run goes on where it was"""
    def __init__(self):
        self.path = WORK / 'scores.json'
        self.known = json.loads(self.path.read_text()) if self.path.exists() else {}

    def get(self, clip, source, mbps, shader, height):
        text = (WORK / shader).read_bytes() if shader else b''
        key = hashlib.sha256(text + f'|colour|{clip}|{source}|{mbps}|{height}'.encode()).hexdigest()
        if key not in self.known:
            small = make_source(clip, source, mbps, height)
            frames = 'format=yuv420p10le,trim=start_frame=8:end_frame=32,settb=1/60,setpts=N'
            graph = (f'[0]{TAGS},{upscale(shader)},{frames},split[d1][d2];'
                     f'[1]{TAGS},{reference_filter(source)},{frames},split[r1][r2];'
                     '[d1][r1]psnr=shortest=1,nullsink;'
                     '[d2][r2]libvmaf=model=version=vmaf_v0.6.1neg:n_threads=4:n_subsample=2')
            log = run(['-init_hw_device', 'vulkan', '-threads', '1', '-i', small, '-threads', '1', '-i', clip,
                       '-filter_complex_threads', '1', '-lavfi', graph, '-f', 'null', '-']).stderr.decode(errors='replace')
            y, u, v = map(float, re.search(r'PSNR y:([\d.]+) u:([\d.]+) v:([\d.]+)', log).groups())
            colour = -10 * np.log10((10 ** (-u / 10) + 10 ** (-v / 10)) / 2)
            self.known[key] = [y, float(re.search(r'VMAF score: ([\d.]+)', log)[1]), float(colour)]
            self.path.write_text(json.dumps(self.known))
        return self.known[key]


def quality(shaders, args):
    fetch(args.clips)
    scores, used = Scores(), clips(args.clips)
    for mbps in args.mbps:
        print(f'\n{len(used)} {args.clips} clips, {args.height}p to 1080p, {mbps} Mbps, sharpness {args.sharpness} %')
        print(' ' * 16 + ''.join(f'{s:>21}' for s in args.sources))
        mean = {name: [np.mean([scores.get(c, s, mbps, shader, args.height) for c in used.values()], 0) for s in args.sources]
                for name, shader in shaders.items()}
        for name, row in mean.items():
            print(f'{name:16}' + ''.join(f'{a:8.2f}/{b:5.2f}/{c:5.2f}' for a, b, c in row), flush=True)
        first = list(shaders)[1]
        for name in shaders:
            if name != first:
                print(f'{name + " - " + first:16}' + ''.join(f'{a:+8.2f}/{b:+5.2f}/{c:+5.2f}' for a, b, c in np.subtract(mean[name], mean[first])))


def halo(shaders, args):
    """An outline around bright text on black hardly changes the scores of a whole picture, so it is counted by itself"""
    fetch(args.clips)

    def luma(path, picture):
        raw = run(['-init_hw_device', 'vulkan', '-threads', '1', '-i', path, '-vf',
                   f'select=eq(n\\,20),{TAGS},{picture},extractplanes=y', '-frames:v', '1', '-f', 'rawvideo', '-']).stdout
        return np.frombuffer(raw, '<u2').reshape(H, W) / 4
    for mbps in args.mbps:
        print(f'\n{mbps} Mbps, sharpness {args.sharpness} %, share of black pixels near something bright that turned grey')
        print(' ' * 21 + ''.join(f'{name:>10}' for name in shaders))
        for name, clip in clips(args.clips).items():
            original = luma(clip, 'format=yuv420p10le')
            near = (maximum_filter(original, 3) < 22) & (maximum_filter(original, 9) > 110)
            if near.sum() < 300:
                continue
            for source in args.sources:
                small = make_source(clip, source, mbps, args.height)
                shares = [np.mean((luma(small, upscale(s)) - original)[near] > 4) * 100 for s in shaders.values()]
                print(f'{name[:11]:12}{source:9}' + ''.join(f'{s:9.1f}%' for s in shares), flush=True)


def gpu(shaders, args):
    """One picture, already on the GPU, drawn many times. Other programs disturb this, so the lowest round counts."""
    fetch('training')
    width, height = map(int, args.size.split('x'))

    def seconds(shader, frames):
        graph = (f'{TAGS},format=yuv420p,hwupload,loop=loop=-1:size=1:start=0,trim=end_frame={frames},'
                 + upscale(shader, width, height, 'rgba'))
        log = run(['-benchmark', '-init_hw_device', 'vulkan=v', '-filter_hw_device', 'v', '-threads', '1', '-i',
                   clips('training')['WITCHER3'], '-vf', graph, '-f', 'null', '-']).stderr.decode(errors='replace')
        return float(re.search(r'rtime=([\d.]+)', log)[1])
    rounds = {name: [] for name in shaders}
    for _ in range(args.rounds):
        for name, shader in shaders.items():
            rounds[name].append((seconds(shader, 1300) - seconds(shader, 100)) / 1200 * 1000)
    for name, ms in rounds.items():
        print(f'{args.size} {name:12} {min(ms):.2f} ms per frame, {min(ms) - min(rounds["none"]):+.2f} ms against no filter')


def crops(shaders, args):
    fetch(args.clips)
    source, mbps, size = args.sources[0], args.mbps[0], '80:60'
    inputs, chains = [], []
    for at in args.at:
        name, x, y = at.split(',')
        clip = clips(args.clips)[name]
        small = make_source(clip, source, mbps, args.height)
        for path, picture in [(clip, reference_filter(source))] + [(small, upscale(s)) for s in shaders.values()]:
            out = f'crop_{len(inputs) // 2}.png'
            run(['-init_hw_device', 'vulkan', '-threads', '1', '-i', path, '-vf',
                 f'select=eq(n\\,20),{TAGS},{picture},crop={size}:{x}:{y},scale=320:240:flags=neighbor:in_color_matrix=bt709,'
                 'format=rgb24,pad=328:248:4:4:0x16171d', '-frames:v', '1', '-update', '1', out])
            inputs += ['-i', out]
    columns = len(shaders) + 1
    for row in range(len(args.at)):
        chains.append(''.join(f'[{row * columns + c}]' for c in range(columns)) + f'hstack={columns}[r{row}]')
    rows = ''.join(f'[r{row}]' for row in range(len(args.at)))
    chains.append(f'{rows}vstack={len(args.at)}' if len(args.at) > 1 else '[r0]null')
    run([*inputs, '-filter_complex', ';'.join(chains), '-frames:v', '1', '-update', '1', 'crops.png'])
    pathlib.Path(args.output).write_bytes((WORK / 'crops.png').read_bytes())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['quality', 'halo', 'gpu', 'crops'])
    parser.add_argument('shaders', nargs='+', metavar='name=file.glsl')
    parser.add_argument('--sharpness', type=int, default=50, help='the slider in percent (default 50)')
    parser.add_argument('--clips', choices=['fresh', 'training', 'final'], default='fresh')
    parser.add_argument('--mbps', nargs='+', default=['50'], help='bit rates, "raw" for no coding (default 50)')
    parser.add_argument('--sources', nargs='+', choices=SOURCES, default=SOURCES)
    parser.add_argument('--height', type=int, default=810, help='of the small picture: 810 is 1080p to 1440p, 540 is 1080p to 4K')
    parser.add_argument('--size', default='2560x1440', help='picture on screen, for gpu')
    parser.add_argument('--rounds', type=int, default=3, help='for gpu')
    parser.add_argument('--at', action='append', metavar='clip,x,y', help='for crops')
    parser.add_argument('--output', default='crops.png', help='for crops')
    options = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    files = {'none': None, **{n: shader_with_sharpness(f, options.sharpness) for n, f in (s.split('=', 1) for s in options.shaders)}}
    if options.command == 'crops' and not options.at:
        parser.error('crops needs --at clip,x,y')
    {'quality': quality, 'halo': halo, 'gpu': gpu, 'crops': crops}[options.command](files, options)
