# Build and check the Windows app the way CI does (.github/workflows/ci.yaml).
#
#   powershell -ExecutionPolicy Bypass -File scripts/dev.ps1 [build|test|check|run]
#
#   build   configure if needed, then build chiaki and chiaki-unit
#   test    run every check in parallel on the existing build
#   check   build, then test (default)
#   run     start the built app, with your own settings
#
# Works on the checkout the current directory is in. Needs MSYS2 with the UCRT64 packages from ci.yaml
# and Node.js. Logs are written to <build>/dev-logs.
param(
	[ValidateSet('build', 'test', 'check', 'run')][string]$Command = 'check',
	[string]$BuildDir = 'build',
	[string]$Msys2 = 'C:\msys64',
	[int]$Jobs = [Math]::Max(1, [int]([Environment]::ProcessorCount * 0.75))
)
$ErrorActionPreference = 'Stop'

$root = git rev-parse --show-toplevel
if($LASTEXITCODE -ne 0) { throw 'Run this from inside the repository.' }
Set-Location $root
$ucrt = Join-Path $Msys2 'ucrt64\bin'
if(-not (Test-Path "$ucrt\cmake.exe")) { throw "No UCRT64 toolchain in $ucrt (see .github/workflows/ci.yaml for the packages)." }
$build = Join-Path $root $BuildDir
$logs = Join-Path $build 'dev-logs'
$env:PATH = "$build\third-party\cpp-steam-tools;$ucrt;$Msys2\usr\bin;$env:PATH"

function Invoke-Logged([string]$Name, [string]$Exe, [string[]]$Arguments) {
	$log = Join-Path $logs "$Name.log"
	$with = if($Arguments) { @{ ArgumentList = $Arguments } } else { @{} } # an empty list is an error
	$p = Start-Process $Exe @with -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError "$log.err"
	$null = $p.Handle # or ExitCode stays empty
	try { $p.PriorityClass = 'BelowNormal' } catch { } # already finished
	[pscustomobject]@{ Name = $Name; Process = $p; Log = $log }
}

function Complete-Logged($Run) {
	$Run.Process.WaitForExit()
	Get-Content "$($Run.Log).err" | Add-Content $Run.Log -Encoding UTF8
	Remove-Item "$($Run.Log).err"
	$Run.Process.ExitCode -eq 0
}

# Starts the real app with a store of its own (InTestStore in gui/src/settings.cpp), never with your settings.
# One at a time: they share that store.
function Invoke-WindowTest([string]$Name, [string]$Variable) {
	$env:CHIAKI_TEST_STORE = '1'
	Set-Item "Env:$Variable" '1'
	try { Invoke-Logged $Name "$build\gui\chiaki.exe" @() }
	finally { Remove-Item Env:CHIAKI_TEST_STORE, "Env:$Variable" }
}

function Invoke-Build {
	if(-not (Test-Path 'third-party\nanopb\CMakeLists.txt')) {
		git submodule update --init --recursive test/munit third-party
		if($LASTEXITCODE -ne 0) { throw 'Could not fetch the submodules.' }
	}
	New-Item -ItemType Directory -Force $logs | Out-Null
	$dir = '"' + $BuildDir + '"' # Start-Process joins the arguments without quoting them
	$steps = @()
	if(-not (Test-Path "$build\build.ninja")) {
		$steps += , @('configure', @('-S', '.', '-B', $dir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCHIAKI_ENABLE_CLI=OFF', '-DCHIAKI_ENABLE_TESTS=ON'))
	}
	$steps += , @('build', @('--build', $dir, '-j', "$Jobs", '--target', 'chiaki', 'chiaki-unit'))
	foreach($step in $steps) {
		$run = Invoke-Logged $step[0] "$ucrt\cmake.exe" $step[1]
		$ok = Complete-Logged $run
		Select-String $run.Log -Pattern 'error:|CMake Error|undefined reference' | Select-Object -First 20 | ForEach-Object { $_.Line }
		if(-not $ok) { throw "$($step[0]) failed, see $($run.Log)" }
		Write-Host "PASS  $($step[0])"
	}
}

# Every .qml and .js file must be listed in qml.qrc, and every listed file must exist
function Test-Qrc {
	$ok = $true
	foreach($qrc in 'gui/src/qml/qml.qrc', 'gui/res/resources.qrc') {
		$dir = Split-Path $qrc
		$listed = @(([xml](Get-Content $qrc -Raw)).RCC.qresource.file | ForEach-Object { if($_ -is [string]) { $_ } else { $_.InnerText } })
		foreach($f in $listed) { if(-not (Test-Path "$dir/$f")) { Write-Host "$qrc lists a missing file: $f"; $ok = $false } }
		if($qrc -notlike '*qml.qrc') { continue }
		$base = (Resolve-Path $dir).Path.Length + 1
		Get-ChildItem $dir -Recurse -File -Include *.qml, *.js | ForEach-Object {
			$f = $_.FullName.Substring($base).Replace('\', '/')
			if($listed -cnotcontains $f) { Write-Host "$qrc does not list: $f"; $ok = $false }
		}
	}
	$ok
}

function Invoke-Tests {
	if(-not (Test-Path "$build\test\chiaki-unit.exe")) { throw 'Nothing built yet, run "build" first.' }
	New-Item -ItemType Directory -Force $logs | Out-Null
	$env:QT_FORCE_STDERR_LOGGING = '1'
	$qml = @(Get-ChildItem gui/src/qml -Recurse -File -Filter *.qml | ForEach-Object { '"' + $_.FullName + '"' })
	$runs = @(
		(Invoke-Logged 'unit' "$build\test\chiaki-unit.exe" @('--log-visible', 'error')),
		(Invoke-Logged 'app-selftest' "$build\gui\chiaki.exe" @('--test-stream-profiles')),
		(Invoke-Logged 'app-start' "$build\gui\chiaki.exe" @('--check-start')),
		(Invoke-WindowTest 'settings-pages' 'CHIAKI_SETTINGS_SELFTEST'), # opens a window for a few seconds, so it needs a GPU (not on CI)
		(Invoke-Logged 'system-advice' 'node' @('test/qml/systemadvice.test.mjs')),
		(Invoke-Logged 'abr-text' 'node' @('test/qml/abrtext.test.mjs')),
		(Invoke-Logged 'route-text' 'node' @('test/qml/routetext.test.mjs')),
		(Invoke-Logged 'privacy' 'node' @('test/qml/privacy.test.mjs')),
		(Invoke-Logged 'stream-view' "$ucrt\qmltestrunner.exe" @('-platform', 'offscreen', '-import', 'test/qml/mock', '-input', 'test/qml')),
		(Invoke-Logged 'qmllint' "$ucrt\qmllint.exe" (@('--unqualified', 'disable') + $qml))
	)
	$failed = @()
	if(Test-Qrc) { Write-Host 'PASS  qrc' } else { $failed += 'qrc' }
	foreach($run in $runs + 'render-count') {
		# Counts pictures, so it waits until the others leave the processor and the store alone
		if($run -eq 'render-count') { $run = Invoke-WindowTest 'render-count' 'CHIAKI_RENDER_SELFTEST' }
		$ok = Complete-Logged $run
		# A page still using something that is gone loads anyway and only warns
		if($run.Name -eq 'settings-pages' -and (Select-String $run.Log -Pattern 'qrc:.*(TypeError|ReferenceError|Unable to assign|non-existent)|selftest.*FAIL' -Quiet)) { $ok = $false }
		if($ok) { Write-Host "PASS  $($run.Name)" }
		else {
			Write-Host "FAIL  $($run.Name), see $($run.Log)"
			Get-Content $run.Log -Tail 15
			$failed += $run.Name
		}
	}
	Select-String (Join-Path $logs 'unit.log') -Pattern 'tests successful' | ForEach-Object { $_.Line }
	if($failed) { throw "Failed: $($failed -join ', ')" }
}

switch($Command) {
	'build' { Invoke-Build }
	'test' { Invoke-Tests }
	'check' { Invoke-Build; Invoke-Tests }
	'run' { & "$build\gui\chiaki.exe" }
}
