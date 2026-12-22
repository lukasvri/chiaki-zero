# Builds test versions of the installer and checks what they do to a PC, from the outside.
#
#   powershell -ExecutionPolicy Bypass -File scripts/test-installer.ps1 [-Package <folder>] [-Compression <Inno Setup value>] [-Part <name>]
#
# Needs Inno Setup 6.7 and the folder that scripts/package-windows-x64.sh makes. The small parts use made-up packages.
# The test versions have their own AppId and name, install under build/installer-test and put their shortcuts there, so a
# real installation, the desktop and the Start menu are left alone. Everything is removed again, also after a failure.
#Requires -PSEdition Desktop
param(
	[string]$Package = 'Chiaki-Zero-Windows-x64',
	[string]$Compression = 'lzma2/fast',
	[string[]]$Part = @('RealPackage', 'OverInstall', 'FolderWithOtherFiles', 'OldWayIn', 'Shortcuts', 'RunningApp')
)
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot
$script = Join-Path $PSScriptRoot 'chiaki-zero.iss'
if(-not [IO.Path]::IsPathRooted($Package)) { $Package = Join-Path $root $Package }
$iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" | Where-Object { Test-Path $_ } | Select-Object -First 1
if(-not $iscc) { throw 'Inno Setup 6 is not installed.' }

$appId = '7D0C7C0B-5B0E-4B53-9A35-6C6F0E3B9D11'
$appName = 'Chiaki-Zero installer test'
$entryKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{$appId}_is1"
$work = Join-Path $root ("build\installer-test\Sm{0} spill {1}" -f [char]0xE5, $PID) # spaces and Norwegian letters
$app = Join-Path $work 'app'
$startMenu = Join-Path $work 'startmenu'
$desktop = Join-Path $work 'desktop'
$settingsKey = "HKCU:\Software\ChiakiInstallerTest$PID"
$started = New-Object Collections.ArrayList # processes to end if the test stops halfway
$failed = New-Object Collections.ArrayList

function Check([string]$Name, [bool]$Ok, $Details) {
	if($Ok) { Write-Host "PASS  $Name"; return }
	Write-Host "FAIL  $Name $(($Details | Select-Object -First 12) -join '; ')"
	[void]$failed.Add($Name)
}

# --- Building ---------------------------------------------------------------------------------------------------------

function Write-File([string]$Path, [string]$Content) {
	[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path))
	[IO.File]::WriteAllText($Path, $Content)
}

# A program that only says that it was started. With --hold it has a window and runs until that is closed. With --stay it
# has none, so others can't close it, like an app that hangs.
function New-FakeExe([string]$Path, [string]$Version) {
	[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path))
	Add-Type -OutputAssembly $Path -OutputType WindowsApplication -ReferencedAssemblies System.Windows.Forms -TypeDefinition @"
[assembly: System.Reflection.AssemblyFileVersion("$Version.0")]
class Fake {
	static void Main(string[] args) {
		string dir = System.IO.Path.GetDirectoryName(typeof(Fake).Assembly.Location);
		System.IO.File.WriteAllText(System.IO.Path.Combine(dir, "started.txt"), "$Version");
		if(args.Length == 0) return;
		if(args[0] == "--stay") System.Threading.Thread.Sleep(120000);
		var window = new System.Windows.Forms.Form { Text = "fake app", ShowInTaskbar = false, Opacity = 0 };
		System.Windows.Forms.Application.Run(window);
	}
}
"@
}

function New-FakePackage([string]$Version, [string[]]$Extra) {
	$dir = Join-Path $work "package-$Version"
	New-FakeExe "$dir\chiaki.exe" $Version
	$files = @('Qt6Core.dll', 'README.md', 'CHANGES-FORK.md', 'LICENSES/MIT.txt', 'platforms/qwindows.dll', 'qml/A/a.qml') + $Extra
	foreach($f in $files) { Write-File "$dir\$f" "$f $Version" }
	Write-File "$dir\package-files.txt" ((@('chiaki.exe', 'package-files.txt') + $files | Sort-Object) -join "`n")
	$dir
}

function New-Setup([string]$From, [string]$Name, [string]$With = 'zip/1') {
	& $iscc /Q "/O$work" "/F$Name" "/DAppId=$appId" "/DAppName=$appName" "/DPackage=$From" "/DCompression=$With" `
		"/DDefaultDir=$app" "/DStartMenuDir=$startMenu" "/DDesktopDir=$desktop" $script | Out-Host
	if($LASTEXITCODE -ne 0) { throw "Inno Setup could not build $Name" }
	Join-Path $work "$Name.exe"
}

# --- Running ----------------------------------------------------------------------------------------------------------

$logs = 0
function Invoke-Setup([string]$Setup, [string[]]$Arguments) {
	$script:logs++
	$log = Join-Path $work "log-$logs-setup.txt"
	$p = Start-Process $Setup (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "`"/LOG=$log`"") + @($Arguments | Where-Object { $_ })) -PassThru
	$null = $p.Handle # or ExitCode stays empty
	if(-not $p.WaitForExit(300000)) { $p.Kill(); throw "$Setup did not end" }
	$p.ExitCode
}

function Wait-For([scriptblock]$Condition, [int]$Seconds = 30) {
	$until = (Get-Date).AddSeconds($Seconds)
	while(-not (& $Condition)) {
		if((Get-Date) -gt $until) { return $false }
		Start-Sleep -Milliseconds 100
	}
	$true
}

# @return the log. The uninstaller goes on in a copy of itself, so the end of the log says when it is done.
function Invoke-Uninstall([string]$Dir = $app) {
	$script:logs++
	$log = Join-Path $work "log-$logs-uninstall.txt"
	if(-not (Test-Path "$Dir\unins000.exe")) { return @("no uninstaller in $Dir") }
	Start-Process "$Dir\unins000.exe" @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "`"/LOG=$log`"") -Wait
	[void](Wait-For { (Test-Path $log) -and ((Get-Content $log -Encoding UTF8 -ErrorAction SilentlyContinue) -match 'Log closed') } 60)
	[void](Wait-For { -not (Test-Path "$Dir\unins000.exe") } 3)
	Get-Content $log -Encoding UTF8
}

function Get-Entry { Get-ItemProperty $entryKey -ErrorAction SilentlyContinue }

# Relative path -> hash. The uninstaller's own files are left out, folders only count when they are empty.
function Get-Tree([string]$Dir) {
	$tree = @{}
	if(-not (Test-Path -LiteralPath $Dir)) { return $tree }
	$sha = [Security.Cryptography.SHA256]::Create()
	foreach($f in [IO.Directory]::GetFiles($Dir, '*', 'AllDirectories')) {
		$rel = $f.Substring($Dir.Length + 1).Replace('\', '/')
		if($rel -match '^unins000\.\w+$') { continue }
		$stream = [IO.File]::Open($f, 'Open', 'Read', 'ReadWrite, Delete')
		$tree[$rel] = [BitConverter]::ToString($sha.ComputeHash($stream))
		$stream.Close()
	}
	foreach($d in [IO.Directory]::GetDirectories($Dir, '*', 'AllDirectories')) {
		if([IO.Directory]::GetFileSystemEntries($d).Length -eq 0) { $tree[$d.Substring($Dir.Length + 1).Replace('\', '/') + '/'] = 'empty folder' }
	}
	$tree
}

function Join-Tree($A, $B) {
	$sum = $A.Clone()
	foreach($k in $B.Keys) { $sum[$k] = $B[$k] }
	$sum
}

# What differs, empty if nothing does
function Compare-Tree($Expected, $Actual) {
	@($Expected.Keys | Where-Object { $Actual[$_] -ne $Expected[$_] } | ForEach-Object { if($Actual.ContainsKey($_)) { "changed: $_" } else { "missing: $_" } }) +
	@($Actual.Keys | Where-Object { -not $Expected.ContainsKey($_) } | ForEach-Object { "left over: $_" })
}

function Check-Tree([string]$Name, $Expected, [string]$Dir) {
	$diff = @(Compare-Tree $Expected (Get-Tree $Dir))
	Check $Name ($diff.Count -eq 0) $diff
}

# --- Windows of the installer -------------------------------------------------------------------------------------------

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class Win {
	delegate bool EnumProc(IntPtr h, IntPtr p);
	[DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr p);
	[DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, EnumProc f, IntPtr p);
	[DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
	[DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr h);
	[DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
	[DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
	[DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, StringBuilder l, uint flags, uint ms, out IntPtr r);
	[DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int i);
	[DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
	public static string Class(IntPtr h) { var s = new StringBuilder(256); GetClassNameW(h, s, 256); return s.ToString(); }
	public static string Text(IntPtr h) { var s = new StringBuilder(4096); IntPtr r; SendMessageTimeoutW(h, 13, (IntPtr)4096, s, 2, 1000, out r); return s.ToString(); }
	public static uint Pid(IntPtr h) { uint p; GetWindowThreadProcessId(h, out p); return p; }
	public static List<IntPtr> Top() { var l = new List<IntPtr>(); EnumWindows((h, p) => { if(IsWindowVisible(h)) l.Add(h); return true; }, IntPtr.Zero); return l; }
	public static List<IntPtr> Children(IntPtr w) { var l = new List<IntPtr>(); EnumChildWindows(w, (h, p) => { if(IsWindowVisible(h) && IsWindowEnabled(h)) l.Add(h); return true; }, IntPtr.Zero); return l; }
	// The button that Enter presses
	public static IntPtr DefaultButton(IntPtr w) { foreach(var h in Children(w)) if(Class(h).Contains("Button") && (GetWindowLongW(h, -16) & 15) == 1) return h; return IntPtr.Zero; }
	[DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr h);
	// What a pressed button tells its parent. BM_CLICK may do nothing while another window is active.
	public static void Click(IntPtr h) { PostMessageW(GetParent(h), 0x111, IntPtr.Zero, h); }
	public static void Close(IntPtr h) { PostMessageW(h, 0x10, IntPtr.Zero, IntPtr.Zero); }
}
'@

function Get-Wizards { [Win]::Top() | Where-Object { [Win]::Class($_) -eq 'TWizardForm' -and [Win]::Text($_) -like "*$appName*" } }
function Get-Wizard { Get-Wizards | Select-Object -First 1 }

function Wait-Wizard {
	[void](Wait-For { Get-Wizard })
	$w = Get-Wizard
	if($w) { [void]$started.Add([int][Win]::Pid($w)) }
	$w
}

# The buttons of a message box, the last choice first. Which one is the default can't be seen while another window is active.
function Get-Buttons($Box) { @([Win]::Children($Box) | Where-Object { [Win]::Class($_) -like '*Button' }) }

# The message box in front of it
function Get-Box($Wizard) {
	$owner = [Win]::Pid($Wizard)
	[Win]::Top() | Where-Object { $_ -ne $Wizard -and [Win]::Pid($_) -eq $owner -and (Get-Buttons $_).Count } | Select-Object -First 1
}

function Stop-Wizard($Wizard) {
	$owner = [Win]::Pid($Wizard)
	[Win]::Close($Wizard)
	[void](Wait-For {
		$ask = Get-Box $Wizard
		if($ask) { [Win]::Click((Get-Buttons $ask)[-1]); Start-Sleep -Milliseconds 300 } # "Exit Setup?" Yes
		-not (Get-Process -Id $owner -ErrorAction SilentlyContinue)
	} 15)
}

# Presses the default button on every page until the installer has ended. While it installs that would be Cancel.
function Complete-Wizard($Wizard) {
	$owner = [Win]::Pid($Wizard)
	Wait-For {
		$button = [Win]::DefaultButton($Wizard)
		$busy = [Win]::Children($Wizard) | Where-Object { [Win]::Class($_) -eq 'TNewProgressBar' }
		if($button -ne [IntPtr]::Zero -and -not $busy) { [Win]::Click($button); Start-Sleep -Milliseconds 300 }
		-not (Get-Process -Id $owner -ErrorAction SilentlyContinue)
	} 60
}

# --- What the apps do -----------------------------------------------------------------------------------------------------

# The folder after an update from inside the app, see UpdateFolder in gui/src/updateinstall.cpp
function Invoke-InAppUpdate([string]$From, [string]$To) {
	$new = Get-Tree $To
	foreach($rel in (Get-Tree $From).Keys) {
		[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName("$app\previous-version\$rel"))
		[IO.File]::Move("$app\$rel", "$app\previous-version\$rel")
	}
	foreach($rel in $new.Keys) {
		[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName("$app\$rel"))
		[IO.File]::Copy("$To\$rel", "$app\$rel")
	}
	Write-File "$app\previous-version\manifest.json" '{ "state": "complete", "version": "1.0.0", "replaced": [], "added": [] }'
	Write-File "$app\.update.lock" '1234'
}

# launchWindowsSwapScript() of versions 2.0.0 to 2.2.0, word for word
$oldUpdater = @'
@echo off
chcp 65001 >nul
setlocal
set "TARGET=%1"
set "STAGED=%2"
set "BACKUP=%3"
for /L %%i in (1,1,30) do (
  tasklist /FI "PID eq %4" 2>nul | find "%4" >nul
  if errorlevel 1 goto :ready
  ping -n 2 127.0.0.1 >nul
)
:ready
move /Y "%TARGET%" "%BACKUP%" >nul 2>&1
if errorlevel 1 (
  start "" "%TARGET%"
  exit /b 1
)
copy /Y "%STAGED%" "%TARGET%" >nul 2>&1
if errorlevel 1 (
  move /Y "%BACKUP%" "%TARGET%" >nul 2>&1
  start "" "%TARGET%"
  exit /b 1
)
del /F /Q "%STAGED%" >nul 2>&1
start "" "%TARGET%"
del /F /Q "%~f0" >nul 2>&1

'@

function Invoke-OldUpdater([string]$Setup, [string]$Dir) {
	$staged = Join-Path $work 'remoteplay_update\chiaki.new.exe'
	[void][IO.Directory]::CreateDirectory((Split-Path $staged))
	Copy-Item $Setup $staged
	$target = "$Dir\chiaki.exe"
	$bat = Join-Path $work 'remoteplay_update\apply_update.bat'
	$text = $oldUpdater.Replace('%1', $target).Replace('%2', $staged).Replace('%3', "$target.bak-" + (Get-Date -Format 'yyyyMMdd-HHmmss')).Replace('%4', '999999')
	[IO.File]::WriteAllText($bat, ($text -replace "`r?`n", "`r`n"))
	Start-Process cmd.exe @('/c', "`"$bat`"") # not hidden, because the installer would inherit that
}

# --- The parts, as numbered in the definition of done ---------------------------------------------------------------------

function Remove-Test {
	# Only this run starts programs with this folder in the command line
	$ours = Get-CimInstance Win32_Process | Where-Object { $_.ProcessId -ne $PID -and "$($_.CommandLine)".Contains($work) }
	foreach($id in @($started) + @($ours | ForEach-Object { $_.ProcessId })) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue }
	$started.Clear()
	$entry = Get-Entry
	if($entry) {
		if($entry.InstallLocation) { [void](Invoke-Uninstall $entry.InstallLocation.TrimEnd('\')) }
		if(Test-Path $entryKey) { Remove-Item $entryKey -Recurse }
	}
	if(Test-Path $settingsKey) { Remove-Item $settingsKey -Recurse }
}

function Test-RealPackage {
	$setup = New-Setup $Package 'real' $Compression
	$size = (Get-Item $setup).Length
	# Versions 2.0.0 to 2.2.0 take no file outside these limits
	Check "setup has a size the old updater takes ($([int]($size / 1MB)) MB)" ($size -ge 1MB -and $size -le 250MB) $size
	$version = ((Get-Item "$Package\chiaki.exe").VersionInfo.FileVersion -split '\.')[0..2] -join '.'
	Check 'setup has the version of the app' ((Get-Item $setup).VersionInfo.FileVersion.Trim() -like "$version*") (Get-Item $setup).VersionInfo.FileVersion

	$code = Invoke-Setup $setup
	Check '1 silent install' ($code -eq 0) "exit code $code"
	$manifest = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($setup))
	Check '1 never asks for an administrator' ($manifest.Contains('level="asInvoker"') -and -not $manifest.Contains('requireAdministrator') -and
		(Test-Path $entryKey) -and [bool](Select-String (Join-Path $work "log-$logs-setup.txt") -Pattern 'Administrative install mode: No' -Quiet)) ''
	Check-Tree '1 every file is there with the same content' (Get-Tree $Package) $app
	$out = Join-Path $work 'version.txt'
	$path = $env:PATH
	try {
		$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot" # without the build tools
		$p = Start-Process "$app\chiaki.exe" --check-start -PassThru -NoNewWindow -RedirectStandardOutput $out -RedirectStandardError "$out.err"
		$null = $p.Handle
		if(-not $p.WaitForExit(60000)) { $p.Kill() }
	} finally { $env:PATH = $path }
	Check '1 the installed app starts' ($p.ExitCode -eq 0 -and "$(Get-Content $out)".Trim() -eq $version) @("exit code $($p.ExitCode)", (Get-Content $out), (Get-Content "$out.err"))
	$entry = Get-Entry
	Check '2 name, version, publisher and folder in Installed apps' ($entry.DisplayName -eq $appName -and $entry.DisplayVersion -eq $version -and
		$entry.InstallLocation -eq "$app\" -and $entry.Publisher -and $entry.UninstallString -eq "`"$app\unins000.exe`"") $entry
	[void](Invoke-Uninstall)
	Check 'real package is uninstalled' (-not (Test-Path $app) -and -not (Get-Entry)) (Get-Tree $app).Keys
}

# What the uninstaller says before it does anything. The answer is no.
function Test-UninstallQuestion {
	Start-Process "$app\unins000.exe"
	$find = { [Win]::Top() | Where-Object { [Win]::Text($_) -like "$appName*" -and [Win]::Class($_) -ne 'TApplication' } | Select-Object -First 1 }
	[void](Wait-For { & $find } 15)
	$box = & $find
	if(-not $box) { Check '7 the uninstaller says that the settings stay' $false 'no window'; return }
	$owner = [Win]::Pid($box)
	$text = ([Win]::Children($box) | ForEach-Object { [Win]::Text($_) }) -join ' '
	[Win]::Click((Get-Buttons $box)[0])
	$ended = Wait-For { -not (Get-Process -Id $owner -ErrorAction SilentlyContinue) } 10
	Check '7 the uninstaller says that the settings stay' ($text -like '*settings, consoles and sign-in are kept*') $text
	Check '7 and a no changes nothing' ($ended -and (Test-Path "$app\chiaki.exe") -and (Get-Entry)) ''
}

function Test-OverInstall {
	$own = @{ 'notes/mine.txt' = 'mine'; 'qml/A/mine.qml' = 'mine too' }
	[void](Invoke-Setup $setup1)
	foreach($f in $own.Keys) { Write-File "$app\$f" $own[$f] }
	$ownTree = @{}
	(Get-Tree $app).GetEnumerator() | Where-Object { $own.ContainsKey($_.Key) } | ForEach-Object { $ownTree[$_.Key] = $_.Value }

	$code = Invoke-Setup $setup2
	Check-Tree '3 newer version over older' (Join-Tree $tree2 $ownTree) $app
	Check '3 Installed apps has the newer version' ($code -eq 0 -and (Get-Entry).DisplayVersion -eq '2.0.0') (Get-Entry).DisplayVersion
	[void](Invoke-Setup $setup1)
	Check-Tree '3 older version over newer' (Join-Tree $tree1 $ownTree) $app
	Check '3 Installed apps has the older version' ((Get-Entry).DisplayVersion -eq '1.0.0') (Get-Entry).DisplayVersion

	# An update from inside the app, then an older installer
	Invoke-InAppUpdate $package1 $package2
	[void](Invoke-Setup $setup1)
	$tree = Get-Tree $app
	foreach($k in @($tree.Keys)) { if($k -match '^(previous-version/|\.update)') { $tree.Remove($k) } }
	$diff = @(Compare-Tree (Join-Tree $tree1 $ownTree) $tree)
	Check '3 over a copy that was updated from inside the app' ($diff.Count -eq 0) $diff

	# The same state, then uninstall. The store stands in for the settings, which are never read here.
	Remove-Item "$app\previous-version" -Recurse
	Invoke-InAppUpdate $package1 $package2
	Write-File "$app\.update-staging\unpacked\Chiaki-Zero-Windows-x64\qml\A\a.qml" 'downloaded'
	Write-File "$app\.update-staging\package.zip" 'downloaded'
	Write-File "$app\previous-version\my copy.txt" 'mine'
	Write-File "$app\previous-version-20260102-030405\mine.txt" 'mine'
	Write-File "$app\previous-version-20260102-030405\Qt6Core.dll" 'old'
	Write-File "$app\previous-versions\README.md" 'a folder of the player with a similar name'
	New-Item $settingsKey -Force | Out-Null
	Set-ItemProperty $settingsKey 'console' 'kept'
	Write-File "$work\Chiaki\settings.ini" 'kept'
	$expected = Join-Tree $ownTree @{}
	(Get-Tree $app).GetEnumerator() | Where-Object { $_.Key -match 'mine\.|my copy|previous-versions' } | ForEach-Object { $expected[$_.Key] = $_.Value }
	$log = Invoke-Uninstall
	Check-Tree "4 uninstall leaves nothing but the player's own files" $expected $app
	Check '4 no entry in Installed apps' (-not (Get-Entry)) ''
	Check '4 the uninstaller itself is gone' (@(Get-ChildItem $app -Filter 'unins*').Count -eq 0) ''
	Check '7 the settings are left alone' ((Get-ItemProperty $settingsKey).console -eq 'kept' -and (Test-Path "$work\Chiaki\settings.ini")) ''
	# Everything the uninstaller says it deletes has to be in the folder, a shortcut of the test or its own copy in TEMP
	$outside = @($log | Where-Object { $_ -match 'Deleting (file|directory): (.+)$' } | ForEach-Object { $Matches[2] } |
		Where-Object { -not $_.StartsWith($app, 'OrdinalIgnoreCase') -and -not $_.StartsWith($startMenu, 'OrdinalIgnoreCase') -and -not $_.StartsWith($desktop, 'OrdinalIgnoreCase') })
	Check '7 nothing outside the folder is deleted' ($outside.Count -eq 0 -and ($log -match 'Deleting file').Count -gt 0) $outside
	Remove-Item $app -Recurse

	[void](Invoke-Setup $setup1)
	Test-UninstallQuestion

	# The power went off while an update from inside the app replaced the files
	[void][IO.Directory]::CreateDirectory("$app\previous-version.new\qml\A")
	[IO.File]::Move("$app\qml\A\a.qml", "$app\previous-version.new\qml\A\a.qml")
	Write-File "$app\qml\A\a.qml" 'new'
	Write-File "$app\new/dir/new.txt" 'new'
	Write-File "$app\previous-version.new\manifest.json" '{ "state": "moving" }'
	Write-File "$app\previous-version.new\manifest.json.aB3dE6" ''
	Write-File "$app\.update-staging\unpacked\Chiaki-Zero-Windows-x64\package-files.txt" ([IO.File]::ReadAllText("$package2\package-files.txt"))
	[void](Invoke-Uninstall)
	Check '4 uninstall after an interrupted update' (-not (Test-Path $app)) (Get-Tree $app).Keys
}

function Test-FolderWithOtherFiles {
	$dir = Join-Path $work 'my things'
	Write-File "$dir\letter.txt" 'mine'
	Write-File "$dir\platforms\list.txt" 'mine'
	[void][IO.Directory]::CreateDirectory("$dir\empty")
	$before = Get-Tree $dir
	$code = Invoke-Setup $setup1 "`"/DIR=$dir`""
	Check "5 install into a folder with the player's files" ($code -eq 0 -and (Test-Path "$dir\chiaki.exe")) "exit code $code"
	[void](Invoke-Uninstall $dir)
	Check-Tree '5 uninstall leaves them alone' $before $dir

	# A file of the player that has the name of a file in the package
	Write-File "$dir\README.md" 'about my things'
	$before = Get-Tree $dir
	$code = Invoke-Setup $setup1 "`"/DIR=$dir`""
	Check "5 the player's own README.md is not replaced" ($code -ne 0 -and -not (Get-Entry)) "exit code $code"
	Check-Tree '5 nothing is changed then' $before $dir
	if(Get-Entry) { [void](Invoke-Uninstall $dir) }

	# A list that wants more than the folder
	$victims = Join-Path $work 'victims'
	foreach($way in 'uninstall', 'install over') {
		[void](Invoke-Setup $setup1)
		foreach($f in 'a.txt', 'b.txt', 'c.txt', 'linked\d.txt') { Write-File "$victims\$f" 'not yours' }
		Write-File "$work\victim.txt" 'not yours'
		Write-File "$app\mine.txt" 'mine'
		Write-File "$app\mine.txt.stream" 'mine'
		New-Item -ItemType Junction "$app\link" -Target "$victims\linked" | Out-Null
		$hostile = @('../victim.txt', '..\victim.txt', 'qml/../../victim.txt', './../victim.txt', '.. /victim.txt', "$victims\a.txt", ("$victims\b.txt").Replace('\', '/'),
			("\\?\$victims\a.txt"), ("//?/$victims/b.txt"), ("\" + "$victims\c.txt".Substring(3)), 'link/d.txt', 'link\d.txt', '..', '.', '', '/', '\', '*', 'mine.*', 'C:', '../victims')
		[IO.File]::AppendAllText("$app\package-files.txt", "`n" + ($hostile -join "`r`n"))
		if($way -eq 'uninstall') { [void](Invoke-Uninstall) } else { [void](Invoke-Setup $setup2) }
		$left = @('victims\a.txt', 'victims\b.txt', 'victims\c.txt', 'victims\linked\d.txt', 'victim.txt', 'app\mine.txt') | Where-Object { -not (Test-Path "$work\$_") }
		Check "5 a hostile file list deletes nothing else ($way)" ($left.Count -eq 0) $left
		if($way -ne 'uninstall') { [void](Invoke-Uninstall) }
		if(Test-Path "$app\link") { [IO.Directory]::Delete("$app\link") } # the link, not what it points to
		if(Test-Path $app) { Remove-Item $app -Recurse }
	}
}

function Test-OldWayIn {
	$old = Join-Path $work 'old copy'
	New-FakeExe "$old\chiaki.exe" '2.2.0'
	Write-File "$old\Qt6Core.dll" 'old'
	Write-File "$old\chiaki.exe.bak-20250101-000000" 'an older backup'
	$oldExe = (Get-Tree $old)['chiaki.exe']
	function Test-OldVersion([string]$When) {
		Check "6 the old version is back in its folder $When" ((Get-Tree $old)['chiaki.exe'] -eq $oldExe -and (Test-Path "$old\chiaki.exe.bak-20250101-000000")) (Get-ChildItem $old | ForEach-Object { "$($_.Name) $($_.Length)" })
	}

	Invoke-OldUpdater $setup1 $old
	$wizard = Wait-Wizard
	Check '6 the old updater opens the installer' ([bool]$wizard) 'no window'
	if(-not $wizard) { return }
	Test-OldVersion 'while the installer is open'
	# The player starts the old version again and updates again, with the first installer still there
	Invoke-OldUpdater $setup1 $old
	[void](Wait-For { @(Get-Wizards).Count -eq 2 })
	Check '6 a second installer opens beside the first' (@(Get-Wizards).Count -eq 2) ''
	Test-OldVersion 'while two installers are open'
	foreach($w in @(Get-Wizards)) { [void]$started.Add([int][Win]::Pid($w)); if($w -ne $wizard) { Stop-Wizard $w } }
	Stop-Wizard $wizard
	Check '6 the installer can be cancelled' (-not (Get-Wizard) -and -not (Test-Path $app) -and -not (Get-Entry)) ''
	Test-OldVersion 'after cancelling'
	$p = Start-Process "$old\chiaki.exe" -PassThru
	Check '6 and starts again' ($p.WaitForExit(10000) -and (Get-Content "$old\started.txt" -ErrorAction SilentlyContinue) -eq '2.2.0') ''

	# A second try, with what the first one left
	Invoke-OldUpdater $setup1 $old
	$wizard = Wait-Wizard
	Check '6 the installer goes through page by page' ((Complete-Wizard $wizard) -and (Test-Path "$app\chiaki.exe")) ''
	Test-OldVersion 'after installing'
	Check '6 it starts the new version at the end' (Wait-For { Test-Path "$app\started.txt" } 10) ''
	$setups = @(Get-ChildItem $old -Filter *.exe | Where-Object { $_.Name -ne 'chiaki.exe' })
	Check '6 the installers left there have names that say so' (@($setups | Where-Object { $_.Name -notlike 'Chiaki-Zero-Setup*' }).Count -eq 0 -and $setups.Count -le 2) $setups.Name
	[void](Invoke-Uninstall)
	if(Test-Path $app) { Remove-Item $app -Recurse }
}

function Get-Shortcuts { @(if(Test-Path "$startMenu\$appName.lnk") { 'start' }) + @(if(Test-Path "$desktop\$appName.lnk") { 'desktop' }) -join '+' }

function Test-Shortcuts {
	function Test-Choice([string]$Name, [string[]]$Arguments, [string]$Expected) {
		$code = Invoke-Setup $setup1 $Arguments
		$found = Get-Shortcuts
		Check "8 shortcuts: $Name" ($code -eq 0 -and $found -eq $Expected -and (Test-Path "$app\chiaki.exe") -and (Get-Entry)) "exit code $code, found '$found', expected '$Expected'"
	}
	Test-Choice 'both unless the player chooses otherwise' @() 'start+desktop'
	$target = (New-Object -ComObject WScript.Shell).CreateShortcut("$desktop\$appName.lnk").TargetPath
	Check '8 shortcuts start the app' ($target -eq "$app\chiaki.exe") $target
	Test-Choice 'only the desktop, the other one is removed' '/TASKS=desktopicon' 'desktop'
	Test-Choice 'the choice is remembered' @() 'desktop'
	Test-Choice 'only the Start menu, the other one is removed' '/TASKS=startmenuicon' 'start'
	Test-Choice 'none, and the app is still installed' '/TASKS=""' ''
	Test-Choice 'none is remembered too' @() ''
	Write-File "$desktop\$appName.lnk" 'a shortcut the player made'
	Test-Choice "a shortcut of the player's own is not removed" @() 'desktop'
	Test-Choice 'both again' '/TASKS="startmenuicon,desktopicon"' 'start+desktop'
	[void](Invoke-Uninstall)
	Check '8 shortcuts are gone after uninstalling' ((Get-Shortcuts) -eq '' -and -not (Test-Path $app)) (Get-Shortcuts)
	Test-Choice 'none on a new PC' '/TASKS=""' ''
	[void](Invoke-Uninstall)
}

function Test-RunningApp {
	[void](Invoke-Setup $setup1)
	$p = Start-Process "$app\chiaki.exe" --hold -PassThru
	[void]$started.Add($p.Id)
	[void](Wait-For { Test-Path "$app\started.txt" } 10)
	$before = Get-Tree $app
	$code = Invoke-Setup $setup2
	Check '9 a silent install does not close a running app' ($code -ne 0 -and -not $p.HasExited) "exit code $code"
	[void](Invoke-Uninstall)
	Check '9 a silent uninstall does not either' (-not $p.HasExited -and (Get-Entry)) ''
	Check-Tree '9 nothing is changed then' $before $app

	# With a wizard the player is asked, on a page with two choices. The first one is to close the app.
	function Start-Wizard {
		$script:logs++
		Start-Process $setup2 "/LANG=english `"/LOG=$(Join-Path $work "log-$logs-wizard.txt")`""
		$wizard = Wait-Wizard
		$asked = Wait-For {
			if([Win]::Children($wizard) | Where-Object { [Win]::Class($_) -eq 'TNewRadioButton' }) { return $true }
			if(Get-Box $wizard) { return $true }
			$button = [Win]::DefaultButton($wizard)
			if($button -ne [IntPtr]::Zero) { [Win]::Click($button); Start-Sleep -Milliseconds 300 }
			$false
		}
		Check '9 the wizard asks before it closes the app' ($asked -and -not $p.HasExited) ''
		Check-Tree '9 nothing is changed before the answer' $before $app
		$wizard
	}
	$wizard = Start-Wizard
	Check '9 the app is closed with a yes' ((Complete-Wizard $wizard) -and $p.HasExited) ''
	$tree = Get-Tree $app
	Check '9 and then replaced' ($tree['chiaki.exe'] -eq $tree2['chiaki.exe']) ''
	if(-not $p.HasExited) { $p.Kill(); $p.WaitForExit() }

	[void](Invoke-Setup $setup1)
	Remove-Item "$app\started.txt" -ErrorAction SilentlyContinue
	$p = Start-Process "$app\chiaki.exe" --stay -PassThru
	[void]$started.Add($p.Id)
	[void](Wait-For { Test-Path "$app\started.txt" } 10)
	$before = Get-Tree $app
	$wizard = Start-Wizard
	[Win]::Click([Win]::DefaultButton($wizard))
	$owner = [Win]::Pid($wizard)
	$ended = Wait-For {
		$box = Get-Box $wizard
		if($box) {
			Get-Buttons $box | Where-Object { [Win]::Text($_) -eq 'Cancel installation' } | ForEach-Object { [Win]::Click($_) }
			Start-Sleep -Milliseconds 300
		}
		-not (Get-Process -Id $owner -ErrorAction SilentlyContinue)
	} 60
	if(-not $ended) { Stop-Process -Id $owner -Force }
	Check '9 the player can stop if the app can not be closed' ($ended -and -not $p.HasExited) "ended: $ended, app closed: $($p.HasExited)"
	Check-Tree '9 which leaves the old version whole' $before $app
	if(-not $p.HasExited) { $p.Kill(); $p.WaitForExit() }
	[void](Invoke-Uninstall)
	if(Test-Path $app) { Remove-Item $app -Recurse }
}

if(-not (Test-Path "$Package\package-files.txt")) { throw "No package in $Package. Make it with scripts/package-windows-x64.sh." }
if(Get-Entry) { throw "A test version is still installed: $((Get-Entry).InstallLocation). Uninstall '$appName' first." }
$time = [Diagnostics.Stopwatch]::StartNew()
try {
	$id = [regex]::Match([IO.File]::ReadAllText($script), '#define AppId "([0-9A-F-]{36})"').Groups[1].Value
	Check 'the app looks for the entry the installer makes' ($id -and $id -ne $appId -and [IO.File]::ReadAllText("$root\gui\src\updateinstall.cpp").Contains("{$id}_is1")) $id

	$package1 = New-FakePackage '1.0.0' 'old-only.dll', 'old/only.txt'
	$package2 = New-FakePackage '2.0.0' 'new.dll', 'new/dir/new.txt'
	$setup1 = New-Setup $package1 'setup1'
	$setup2 = New-Setup $package2 'setup2'
	$tree1 = Get-Tree $package1
	$tree2 = Get-Tree $package2
	foreach($name in $Part -split ',') { # with -File a list comes as one text
		try { & "Test-$name" } catch { Check "$name runs to the end" $false "$_ $($_.InvocationInfo.PositionMessage)" }
		Remove-Test
	}
} finally {
	Remove-Test
	if(-not $failed.Count -and (Test-Path $work)) { Remove-Item -LiteralPath $work -Recurse -Force }
}
Write-Host "Took $([int]$time.Elapsed.TotalSeconds) s"
if($failed.Count) { throw "Failed: $($failed.Count) check(s). The logs are in $work" }
Write-Host 'All installer checks passed'
