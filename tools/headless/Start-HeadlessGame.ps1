<#
.SYNOPSIS
    Starts Fallout 4 VR with no headset, in a save, for an automated test driven through devbench; -Stop ends it.

.DESCRIPTION
    Start:
      1. Turns SteamVR's null driver on (SteamVR-NullDriver.ps1), so SteamVR starts with no headset.
      2. Turns VReload's bAutoLoadLastSave on, so the newest save loads from the main menu.
      3. Launches the game through MO2 (its f4sevr_loader executable, in the instance's Default profile).
      4. Waits for devbench to answer on its port, then for VReload's log to say the world is running.
    A test then drives the game through devbench's REST API (http://127.0.0.1:<port>/api/tool/<tool>) or edits
    VReload.toml, which the game reloads live.

    Stop: quits the game (devbench's quit, else the console's qqq), closes SteamVR, and turns the null driver and
    bAutoLoadLastSave back off, so the headset and the game are as they were.

    Needs devbench enabled in MO2 (mods\devbench), and SteamVR closed before Start.

.EXAMPLE
    .\Start-HeadlessGame.ps1          # start, and wait for the world
    .\Start-HeadlessGame.ps1 -Stop    # quit and put everything back
#>
param(
    [switch]$Stop,
    [string]$Instance = 'Fallout 4 VR',
    [string]$Executable = 'f4sevr_loader',
    [int]$TimeoutSeconds = 300,
    [string]$MO2Profile = 'Default'
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$myGames = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Fallout4VR'
$config = Join-Path $myGames 'Mods_Config\VReload\VReload.toml'
$log = Join-Path $myGames 'F4SE\VReload.log'
$mo2Instance = Join-Path $env:LOCALAPPDATA "ModOrganizer\$Instance"
$runtimeJson = Join-Path $mo2Instance 'mods\devbench\F4SE\Plugins\devbench\runtime.json'

function Set-ConfigBool([string]$key, [bool]$value)
{
    $text = [IO.File]::ReadAllText($config)
    $new = [regex]::Replace($text, "(?m)^($key\s*=\s*)(true|false)", "`${1}$($value.ToString().ToLower())")
    if ($new -ne $text) {
        [IO.File]::WriteAllText($config, $new, (New-Object Text.UTF8Encoding $false))
    }
}

function Get-DevbenchUrl
{
    $port = 8931
    if (Test-Path $runtimeJson) {
        try { $port = (Get-Content $runtimeJson -Raw | ConvertFrom-Json).port } catch {}
    }
    return "http://127.0.0.1:$port"
}

function Find-MO2
{
    $running = Get-Process ModOrganizer -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($running) {
        return $running.Path
    }
    foreach ($candidate in 'C:\Modding\MO2\ModOrganizer.exe', "$env:ProgramFiles\Mod Organizer 2\ModOrganizer.exe") {
        if (Test-Path $candidate) {
            return $candidate
        }
    }
    throw 'ModOrganizer.exe not found: pass its folder in the script or start MO2 once.'
}

if ($Stop) {
    $url = Get-DevbenchUrl
    $game = Get-Process Fallout4VR -ErrorAction SilentlyContinue
    if ($game) {
        try {
            Invoke-RestMethod "$url/api/tool/quit" -Method Post -ContentType application/json -Body '{}' -TimeoutSec 10 | Out-Null
        } catch {
            try {
                Invoke-RestMethod "$url/api/tool/console" -Method Post -ContentType application/json -Body '{"command":"qqq"}' -TimeoutSec 10 | Out-Null
            } catch {}
        }
        if (-not $game.WaitForExit(30000)) {
            $game | Stop-Process -Force
        }
    }
    # SteamVR, which the game started, closes now so the null driver can be turned off
    # (room setup first: left open, it starts SteamVR again)
    foreach ($name in 'steamvr_room_setup', 'vrmonitor', 'vrcompositor', 'vrdashboard', 'vrwebhelper', 'vrserver') {
        Get-Process $name -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Seconds 3
    & (Join-Path $here 'SteamVR-NullDriver.ps1') -Off
    Set-ConfigBool 'bAutoLoadLastSave' $false
    'Stopped: game and SteamVR closed, the headset back, bAutoLoadLastSave off.'
    return
}

if (Get-Process Fallout4VR -ErrorAction SilentlyContinue) {
    throw 'Fallout 4 VR is already running.'
}
if (-not (Test-Path (Join-Path $mo2Instance 'mods\devbench\F4SE\Plugins\devbench.dll'))) {
    throw "devbench isn't installed in MO2 (mods\devbench)."
}

& (Join-Path $here 'SteamVR-NullDriver.ps1') -On
Set-ConfigBool 'bAutoLoadLastSave' $true
$logStart = if (Test-Path $log) { (Get-Item $log).LastWriteTime } else { Get-Date 0 }

# SteamVR first, as when playing: started by the game's own VR init it was closed with the game seconds in
$steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
$steamvrBin = Join-Path $steam 'steamapps\common\SteamVR\bin\win64'
if (-not (Get-Process vrserver -ErrorAction SilentlyContinue)) {
    # through Explorer, so it isn't an administrator's when this shell is: Steam can't talk to one that is, and the game
    # then waits forever
    Start-Process explorer.exe -ArgumentList (Join-Path $steamvrBin 'vrstartup.exe')
    'Starting SteamVR (null headset)...'
    $ready = (Get-Date).AddSeconds(60)
    while ((Get-Date) -lt $ready -and -not (Get-Process vrcompositor -ErrorAction SilentlyContinue)) {
        Start-Sleep -Seconds 1
    }
    # it settles, and opens room setup now if it still wants one: closed before the game, whom it would quit
    Start-Sleep -Seconds 8
}
Get-Process steamvr_room_setup -ErrorAction SilentlyContinue | Stop-Process -Force
if (-not (Get-Process vrserver -ErrorAction SilentlyContinue)) {
    throw "SteamVR didn't start (C:\Program Files (x86)\Steam\logs\vrserver.txt says why)."
}

$mo2 = Find-MO2
Start-Process -FilePath $mo2 -ArgumentList "-p", $MO2Profile, "`"moshortcut://$($Instance):$Executable`""
"Launched '$Executable' through MO2; waiting for the game..."

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
$url = $null
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 3
    $candidate = Get-DevbenchUrl
    try {
        Invoke-RestMethod "$candidate/api/tools" -TimeoutSec 3 | Out-Null
        $url = $candidate
        break
    } catch {}
}
if (-not $url) {
    throw "devbench never answered in $TimeoutSeconds s; check the game started (MO2, SteamVR)."
}
"devbench answers at $url; waiting for the save to load..."

while ((Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 3
    if ((Test-Path $log) -and (Get-Item $log).LastWriteTime -gt $logStart) {
        if (Select-String -Path $log -Pattern 'Loading screen closed' -Quiet) {
            "In game. devbench: $url"
            return
        }
    }
}
throw "The save never finished loading in $TimeoutSeconds s (the log says why: $log)."
