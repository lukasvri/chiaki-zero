# Prepare and run ZeroWave v2 training for PS5 gameplay (GTA, Ace Combat, 30/60 fps motion) on NVIDIA,
# targeting fast playback on Intel Arc 140T laptops.
#
# By default (without -Run) this script downloads NOTHING and starts NO training: it only verifies
# the NVIDIA/ffmpeg/Python environment, creates build/zerowave/custom_clips/, runs the offline
# shader selftest, and prints the exact command to start when ready.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts/zerowave/train.ps1              # readiness check only
#   powershell -ExecutionPolicy Bypass -File scripts/zerowave/train.ps1 -Run         # run full training + compare
param(
    [switch]$Run,
    [ValidateSet('fast4x4', 'balanced4x4', 'full6x6')][string]$Arch = 'fast4x4',
    [ValidateSet('ps5_gameplay', 'default')][string]$Profile = 'ps5_gameplay'
)
$ErrorActionPreference = 'Stop'

$root = git rev-parse --show-toplevel
if ($LASTEXITCODE -ne 0) { throw 'Run this from inside the repository.' }
Set-Location $root

$uvCmd = Get-Command uv -ErrorAction SilentlyContinue
if ($uvCmd) {
    $uv = $uvCmd.Source
} else {
    $fallbackUv = Join-Path $env:LOCALAPPDATA 'Python\pythoncore-3.14-64\Scripts\uv.exe'
    if (Test-Path $fallbackUv) { $uv = $fallbackUv } else { throw 'uv not found. Install uv or put python with numpy+scipy on PATH.' }
}

$ffmpeg = if ($env:FFMPEG) { $env:FFMPEG } elseif (Test-Path 'C:\msys64\ucrt64\bin\ffmpeg.exe') { 'C:\msys64\ucrt64\bin\ffmpeg.exe' } else { 'ffmpeg' }
$env:FFMPEG = $ffmpeg

$customDir = Join-Path $root 'build\zerowave\custom_clips'
New-Item -ItemType Directory -Force $customDir | Out-Null

Write-Host '=== ZeroWave PS5 Gameplay Training Readiness ==='
$filters = & $ffmpeg -hide_banner -filters 2>&1
$encoders = & $ffmpeg -hide_banner -encoders 2>&1
$hasPlacebo = [bool]($filters | Select-String 'libplacebo')
$hasVmaf = [bool]($filters | Select-String 'libvmaf')
$hasNvenc = [bool]($encoders | Select-String 'hevc_nvenc')
Write-Host ("ffmpeg      : {0}" -f $ffmpeg)
Write-Host ("libplacebo  : {0}" -f $hasPlacebo)
Write-Host ("libvmaf     : {0}" -f $hasVmaf)
Write-Host ("hevc_nvenc  : {0}" -f $hasNvenc)
if (-not ($hasPlacebo -and $hasVmaf -and $hasNvenc)) {
    throw 'ffmpeg is missing one of libplacebo, libvmaf, or hevc_nvenc.'
}

$customClips = @(Get-ChildItem $customDir -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.mp4', '.mkv', '.mov', '.y4m', '.ts', '.webm' })
Write-Host ("Custom clips: {0} in {1}" -f $customClips.Count, $customDir)
Write-Host '  (Drop 1080p or 4K PS5 gameplay clips of GTA, Ace Combat, etc. here before running.)'

& $uv run --with numpy --with scipy python scripts/zerowave/fit.py selftest
if ($LASTEXITCODE -ne 0) { throw 'fit.py selftest failed.' }

$sol = "build/zerowave/solution_${Arch}_${Profile}.json"
$outShader = "build/zerowave/ZeroWave_${Arch}_${Profile}.glsl"
$gameplayFlag = if ($Profile -eq 'ps5_gameplay') { @('--gameplay') } else { @() }

if (-not $Run) {
    Write-Host ''
    Write-Host 'Ready! No downloads or training were started.'
    Write-Host 'To start training when ready, run:'
    Write-Host ("  powershell -ExecutionPolicy Bypass -File scripts/zerowave/train.ps1 -Run -Arch {0} -Profile {1}" -f $Arch, $Profile)
    exit 0
}

Write-Host ''
Write-Host "Starting sampling + training ($Arch / $Profile)..."
& $uv run --with numpy --with scipy python scripts/zerowave/fit.py samples @gameplayFlag
if ($LASTEXITCODE -ne 0) { throw 'samples failed' }
& $uv run --with numpy --with scipy python scripts/zerowave/fit.py fit --arch $Arch --profile $Profile @gameplayFlag --solution $sol
if ($LASTEXITCODE -ne 0) { throw 'fit failed' }
& $uv run --with numpy --with scipy python scripts/zerowave/fit.py shader $outShader --solution $sol
if ($LASTEXITCODE -ne 0) { throw 'shader generation failed' }
& $uv run --with numpy --with scipy python scripts/zerowave/compare.py quality old=gui/res/shaders/ZeroWave43.glsl new=$outShader --clips fresh
if ($LASTEXITCODE -ne 0) { throw 'compare quality failed' }
& $uv run --with numpy --with scipy python scripts/zerowave/compare.py halo old=gui/res/shaders/ZeroWave43.glsl new=$outShader --sources bicubic blur
if ($LASTEXITCODE -ne 0) { throw 'compare halo failed' }
& $uv run --with numpy --with scipy python scripts/zerowave/compare.py gpu old=gui/res/shaders/ZeroWave43.glsl new=$outShader --size 2560x1440
if ($LASTEXITCODE -ne 0) { throw 'compare gpu failed' }
