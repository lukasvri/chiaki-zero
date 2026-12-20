# Kjor dette pa Windows-PC-en som star pa same lokalnett som PS5-en (PowerShell som administrator for a endre rute).
# Finner PS5-en passivt via UDP 9302 (vekker IKKE PS5-en), deler BARE PS5-ens /32-IP via Tailscale,
# og sjekker direkte UDP vs DERP-relay samt hvilemodus.
#
# Eksempel:
#   .\del-ps5-via-tailscale.ps1                  # Finn PS5 og del /32-rute
#   .\del-ps5-via-tailscale.ps1 -StatusOnly      # Kun diagnose (trenger ikke admin)
#   .\del-ps5-via-tailscale.ps1 -ConsoleName PS5 # Velg bestemt konsollnavn hvis flere finnes

param(
    [string]$ConsoleName = '',
    [switch]$StatusOnly
)

$ErrorActionPreference = 'Stop'

$ts = "$env:ProgramFiles\Tailscale\tailscale.exe"
if (-not (Test-Path $ts)) {
    Write-Host 'Fant ikke Tailscale pa denne PC-en.' -ForegroundColor Red
    return
}

# 1. Sjekk Tailscale-status (direkte UDP vs DERP og eksisterende ruter)
Write-Host 'Sjekker Tailscale-status...'
$tsStatus = & $ts status --json | ConvertFrom-Json
if ($tsStatus.BackendState -ne 'Running') {
    Write-Host "Tailscale kjorer ikke (BackendState=$($tsStatus.BackendState)). Start Tailscale forst." -ForegroundColor Red
    return
}

$routes = @($tsStatus.Self.PrimaryRoutes)
Write-Host "Tailscale kjorer. Godkjente subnet-ruter fra denne PC-en: $($routes.Count)" -ForegroundColor Cyan
foreach ($prop in $tsStatus.Peer.PSObject.Properties) {
    $p = $prop.Value
    if ($p.Online) {
        $mode = if ($p.CurAddr) { 'DIRECT (UDP)' } elseif ($p.Relay) { "DERP-RELAY ($($p.Relay)) - ADVARSEL: gir hoyere jitter!" } else { 'idle' }
        $color = if ($p.CurAddr) { 'Green' } elseif ($p.Relay) { 'Yellow' } else { 'Gray' }
        Write-Host "  Peer $($p.HostName) ($($p.OS)): $mode" -ForegroundColor $color
    }
}

# 2. Sjekk AC-hvilemodus (subnet-ruteren mister forbindelsen hvis PC-en sover)
$sleepLine = powercfg /q SCHEME_CURRENT SUB_SLEEP STANDBYIDLE 2>$null | Select-String 'Current AC Power Setting Index'
if ($sleepLine) {
    $hex = ($sleepLine.ToString() -split ':')[-1].Trim()
    if ($hex -ne '0x00000000') {
        $secs = [Convert]::ToInt32($hex, 16)
        Write-Host "ADVARSEL: Denne PC-en gar i hvilemodus etter $([Math]::Round($secs / 60)) min pa strom. Da brytes Tailscale-ruten til PS5." -ForegroundColor Yellow
    } else {
        Write-Host 'Stromstyring OK: PC-en gar ikke i hvilemodus pa strom.' -ForegroundColor Green
    }
}

# 3. Passiv oppdagelse av PS5 pa LAN (SRCH pa UDP 9302 vekker ikke hvilemodus)
Write-Host 'Leter etter PS5 pa lokalnettet (passiv SRCH, vekker ikke konsollen)...'
$found = @{}
$udp = New-Object Net.Sockets.UdpClient
$udp.EnableBroadcast = $true
$udp.Client.ReceiveTimeout = 1500
$msg = [Text.Encoding]::ASCII.GetBytes("SRCH * HTTP/1.1`ndevice-discovery-protocol-version:00030010`n")
for ($i = 0; $i -lt 3; $i++) {
    [void]$udp.Send($msg, $msg.Length, '255.255.255.255', 9302)
    $ep = New-Object Net.IPEndPoint([Net.IPAddress]::Any, 0)
    try {
        while ($true) {
            $data = [Text.Encoding]::ASCII.GetString($udp.Receive([ref]$ep))
            $nameLine = ($data -split "`n" | Where-Object { $_ -like 'host-name:*' } | Select-Object -First 1)
            $name = if ($nameLine) { ($nameLine -replace '^host-name:', '').Trim() } else { 'PS5' }
            $state = if ($data -match '200 Ok') { 'pa' } elseif ($data -match '620') { 'hvilemodus' } else { 'ukjent' }
            $found[$ep.Address.ToString()] = "$name ($state)"
        }
    } catch { }
}
$udp.Close()

if ($found.Count -eq 0) {
    Write-Host 'Fant ingen PS5. Sjekk at den er pa eller i hvilemodus med "Forbli tilkoblet internett" slatt pa.' -ForegroundColor Yellow
    return
}

$found.GetEnumerator() | ForEach-Object { Write-Host "Fant: $($_.Value) pa $($_.Key)" -ForegroundColor Green }

$ip = $null
if ($ConsoleName) {
    $ip = @($found.Keys | Where-Object { $found[$_] -like "$ConsoleName*" })[0]
    if (-not $ip) {
        Write-Host "Fant ikke konsoll som matcher '$ConsoleName'." -ForegroundColor Yellow
        return
    }
} elseif ($found.Count -eq 1) {
    $ip = @($found.Keys)[0]
} else {
    Write-Host 'Fant flere konsoller. Kjor pa nytt med -ConsoleName "<navn>".' -ForegroundColor Yellow
    return
}

$targetRoute = "$ip/32"
$alreadyApproved = $routes -contains $targetRoute
if ($alreadyApproved) {
    Write-Host "Ruten $targetRoute er allerede delt og godkjent i Tailscale." -ForegroundColor Green
}

if ($StatusOnly) {
    Write-Host ''
    Write-Host 'StatusOnly ferdig. Tips pa laptopen:' -ForegroundColor Cyan
    Write-Host '  1. Sjekk at "tailscale ping <denne-pc>" viser "via <ip>:port" (direkte UDP), ikke DERP.'
    Write-Host '  2. Legg til PS5-ens LAN-IP som manuell konsoll i RemotePlay-Intel (uten PSN).'
    Write-Host '  3. Sjekk [netquality] launch ... mtu= i sesjonsloggen (forventet ~1280 over Tailscale).'
    return
}

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host 'Start PowerShell som administrator for a endre Tailscale-ruter (eller bruk -StatusOnly).' -ForegroundColor Red
    return
}

$allRoutes = @($routes | Where-Object { $_ })
if (-not ($allRoutes -contains $targetRoute)) {
    $allRoutes += $targetRoute
}
$routeArg = ($allRoutes | Select-Object -Unique) -join ','
Write-Host "Deler ruter via Tailscale: $routeArg ..."
& $ts set --advertise-routes="$routeArg"
if ($LASTEXITCODE -ne 0) {
    Write-Host 'tailscale set feilet.' -ForegroundColor Red
    return
}

Write-Host ''
Write-Host "Ferdig pa $($env:COMPUTERNAME). PS5-rute: $targetRoute" -ForegroundColor Green
if (-not $alreadyApproved) {
    Write-Host 'Neste steg: godkjenn ruten i Tailscale-adminpanelet:'
    Write-Host "  https://login.tailscale.com/admin/machines -> $($env:COMPUTERNAME) -> ... -> Edit route settings -> huk av $targetRoute -> Save"
}
