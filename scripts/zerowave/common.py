# SPDX-License-Identifier: MIT
"""Shared by fit.py and compare.py: test clips, scaled-down and coded sources, ffmpeg. See README.md.

Everything large stays in the work folder (build/zerowave, or ZEROWAVE_WORK). Only one ffmpeg runs at a time and only
single frames are read into Python, so about 2 GB of free memory is enough.
"""
import hashlib
import os
import pathlib
import re
import shutil
import subprocess
import time
import urllib.request

REPO = pathlib.Path(__file__).resolve().parents[2]
SHADERS = REPO / 'gui/res/shaders'
WORK = pathlib.Path(os.environ.get('ZEROWAVE_WORK', REPO / 'build/zerowave'))


def _find_ffmpeg():
    if os.environ.get('FFMPEG'):
        return os.environ['FFMPEG']
    found = shutil.which('ffmpeg')
    if found:
        return found
    msys = pathlib.Path(r'C:\msys64\ucrt64\bin\ffmpeg.exe')
    return str(msys) if msys.exists() else 'ffmpeg'


FFMPEG = _find_ffmpeg()

URL = 'https://media.xiph.org/video/derf/'
W, H = 1920, 1080
Y4M_HEADER = b'YUV4MPEG2 W1920 H1080 F60:1 Ip A0:0 C420jpeg\n'
FRAME_BYTES = len(b'FRAME\n') + W * H * 3 // 2

# Public game clips: the table is fitted on these frames ...
TRAINING = {'GTAV': 900, 'WITCHER3': 900, 'Fallout4': 900, 'CSGO': 900, 'RUST': 900, 'DOTA2': 0,
            'EuroTruckSimulator2': 0, 'Hearthstone': 0, 'MINECRAFT': 0, 'STARCRAFT': 0}
# ... and tested on later ones, and on two films it has never seen
FRESH_FROM = 2400
FILMS = {'BBB': 'BBB/BBB-1080-png/big_buck_bunny_%05d.png', 'ED': 'ED/ED-1080-png/%05d.png'}
FILM_FROM = 7000
FRAMES, FRESH_FRAMES = 40, 32
# A last set for a finished filter. Use it once: a filter that was tuned on it is no longer tested by it.
FINAL_FROM, FINAL_FILMS = 3360, {'BBB': 3000, 'ED': 10000}

# How the full-size picture was made smaller. "softref": the original is soft too, so sharpening it is wrong.
SOURCES = ['bicubic', 'lanczos', 'area', 'bilinear', 'blur', 'softref']

# Without the same tags on both sides, ffmpeg converts the colours of one of them
TAGS = 'setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv'


def clips(which):
    """name -> path, relative to the work folder"""
    if which == 'training':
        return {c: f'clips/{c}.y4m' for c in TRAINING}
    return {c: f'clips/{which}_{c}.y4m' for c in [*TRAINING, *FILMS]}


def run(args, tries=4):
    """ffmpeg in the work folder; tried again, because it fails when memory is short"""
    for i in range(tries):
        r = subprocess.run([FFMPEG, '-hide_banner', '-nostdin', '-y', *args], capture_output=True, cwd=WORK,
                           stdin=subprocess.DEVNULL)
        if r.returncode == 0:
            return r
        time.sleep(3 + 3 * i)
    raise SystemExit('ffmpeg failed: ' + r.stderr.decode(errors='replace')[-900:])


def _download(url, start=None, length=None):
    headers = {} if start is None else {'Range': f'bytes={start}-{start + length - 1}'}
    for i in range(4):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=120) as r:
                data = r.read()
            break
        except OSError:  # also urllib's own errors; the server is sometimes out of reach for a moment
            if i == 3:
                raise
            time.sleep(5 + 10 * i)
    if length is not None and len(data) != length:
        raise SystemExit(f'{url}: got {len(data)} bytes, expected {length}')
    return data


def fetch(which):
    """Download only the frames that are used: 125 MB for each game, 60 to 100 MB for each film"""
    (WORK / 'clips').mkdir(parents=True, exist_ok=True)
    for name, path in clips(which).items():
        out = WORK / path
        if out.exists():
            continue
        part = out.with_suffix('.part')
        if name in FILMS:
            pics = WORK / f'clips/{which}_{name}'
            first = FILM_FROM if which == 'fresh' else FINAL_FILMS[name]
            pics.mkdir(exist_ok=True)
            for i in range(FRESH_FRAMES):
                png = pics / f'{i:02}.png'
                if not png.exists():
                    png.write_bytes(_download(URL.replace('video/derf/', '') + FILMS[name] % (first + i)))
            run(['-framerate', '60', '-i', f'clips/{which}_{name}/%02d.png', '-vf',
                 'scale=out_color_matrix=bt709:out_range=tv:flags=bicubic+accurate_rnd+full_chroma_int,format=yuv420p',
                 '-strict', '-1', '-f', 'yuv4mpegpipe', f'clips/{part.name}'])
        else:
            first, count = ((TRAINING[name], FRAMES) if which == 'training' else
                            (FRESH_FROM if which == 'fresh' else FINAL_FROM, FRESH_FRAMES))
            with open(part, 'wb') as f:
                f.write(Y4M_HEADER)
                for i in range(first, first + count, 8):
                    data = _download(f'{URL}twitch/y4m/{name}.y4m', len(Y4M_HEADER) + i * FRAME_BYTES, 8 * FRAME_BYTES)
                    if not data.startswith(b'FRAME\n'):
                        raise SystemExit(f'{name}: the file on the server is not laid out as expected')
                    f.write(data)
        part.replace(out)
        print('fetched', path, flush=True)


def reference_filter(source):
    return 'format=yuv420p10le' + (',gblur=sigma=0.6' if source == 'softref' else '')


def make_source(clip, source, mbps, height=810):
    """The small picture as the console would send it. mbps is for 1080p and is lowered with the number of pixels, so the
    coding is as hard as in a real stream; 'raw' is not coded with loss. Needs an NVIDIA GPU for hevc_nvenc."""
    width = height * 16 // 9
    path = f'sources/{pathlib.PurePath(clip).stem}_{source}_{mbps}_{height}.mkv'
    if (WORK / path).exists():
        return path
    (WORK / 'sources').mkdir(parents=True, exist_ok=True)
    scale = f'scale={width}:{height}:flags='
    down = {'bicubic': scale + 'bicubic+accurate_rnd', 'lanczos': scale + 'lanczos+accurate_rnd', 'area': scale + 'area',
            'bilinear': scale + 'bilinear+accurate_rnd', 'blur': 'gblur=sigma=0.6,' + scale + 'bicubic+accurate_rnd',
            'softref': scale + 'bicubic+accurate_rnd,gblur=sigma=0.6'}[source]
    if mbps == 'raw':
        codec = ['-c:v', 'ffv1', '-level', '3']
    else:
        rate = float(mbps) * width * height / (W * H)
        codec = ['-c:v', 'hevc_nvenc', '-preset', 'p4', '-tune', 'ull', '-rc', 'cbr', '-b:v', f'{rate:.3f}M',
                 '-maxrate', f'{rate:.3f}M', '-bufsize', f'{rate / 20:.4f}M', '-g', '9999', '-bf', '0']
    run(['-threads', '1', '-i', clip, '-vf', down + ',format=yuv420p', *codec, '-f', 'matroska', path + '.part'])
    (WORK / (path + '.part')).replace(WORK / path)
    return path


def shader_with_sharpness(path, percent):
    """The shader as the app loads it (Settings::UpscaleSharpnessToRcasDefine); returns a path for ffmpeg"""
    text = pathlib.Path(path).read_text(encoding='utf-8')
    text, n = re.subn(r'#define SHARPNESS [0-9.]+', f'#define SHARPNESS {2 * (1 - percent / 100):.2f}', text)
    if not n:
        raise SystemExit(f'No SHARPNESS define in {path}')
    (WORK / 'shaders').mkdir(parents=True, exist_ok=True)
    out = f'shaders/{pathlib.PurePath(path).stem}_{percent}_{hashlib.sha256(text.encode()).hexdigest()[:8]}.glsl'
    (WORK / out).write_text(text, encoding='utf-8', newline='\n')
    return out
