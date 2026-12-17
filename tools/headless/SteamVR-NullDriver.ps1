<#
.SYNOPSIS
    Turns SteamVR's null driver on or off, so Fallout 4 VR runs with no headset (an automated test), or back to the real one.

.DESCRIPTION
    On: SteamVR uses its built-in null driver, a fake headset with no controllers, instead of the real one (driver_null
    enabled, steamvr.forcedDriver = "null", requireHmd = false, activateMultipleDrivers = true). devbench's input tool
    gives the game its controllers and head. Off: those keys go back to what they were before On. The first On copies
    steamvr.vrsettings to steamvr.vrsettings.vreload-backup.

    SteamVR reads the file as it starts: run this with SteamVR closed. It refuses while vrserver runs.

.EXAMPLE
    .\SteamVR-NullDriver.ps1 -On
    .\SteamVR-NullDriver.ps1 -Off
    .\SteamVR-NullDriver.ps1          # says which it is
#>
param(
    [switch]$On,
    [switch]$Off
)

$ErrorActionPreference = 'Stop'

$steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
$file = Join-Path $steam 'config\steamvr.vrsettings'
$backup = "$file.vreload-backup"
# what On changes, so Off can put back exactly that: written beside the file
$saved = "$file.vreload-null-saved.json"

# The null headset's play area. With none, SteamVR's monitor opens room setup as the game starts, and opening it quits
# the game. The null driver reports no universe (0) and SteamVR reads its play area from config\chaperone_info.vrchap,
# which a headset with a driver of its own (Oculus, Steam Link) doesn't use: it is written only where there is none, and
# -Off removes only one this script made.
$nullPlayArea = Join-Path $steam 'config\chaperone_info.vrchap'
$nullPlayAreaMark = "$nullPlayArea.vreload-made"

function Write-NullPlayArea
{
    if (Test-Path $nullPlayArea) {
        return
    }
    New-Item -ItemType Directory -Force (Split-Path $nullPlayArea) | Out-Null
    $chaperone = [ordered]@{
        jsonid    = 'chaperone_info'
        universes = @(
            [ordered]@{
                collision_bounds = @(
                    @(@(-1.0, 0.0, -1.0), @(-1.0, 2.43, -1.0), @(-1.0, 2.43, 1.0), @(-1.0, 0.0, 1.0)),
                    @(@(-1.0, 0.0, 1.0), @(-1.0, 2.43, 1.0), @(1.0, 2.43, 1.0), @(1.0, 0.0, 1.0)),
                    @(@(1.0, 0.0, 1.0), @(1.0, 2.43, 1.0), @(1.0, 2.43, -1.0), @(1.0, 0.0, -1.0)),
                    @(@(1.0, 0.0, -1.0), @(1.0, 2.43, -1.0), @(-1.0, 2.43, -1.0), @(-1.0, 0.0, -1.0))
                )
                play_area        = @(2.0, 2.0)
                seated           = [ordered]@{ translation = @(0.0, 0.0, 0.0); yaw = 0.0 }
                standing         = [ordered]@{ translation = @(0.0, 0.0, 0.0); yaw = 0.0 }
                time             = (Get-Date).ToUniversalTime().ToString('ddd MMM dd HH:mm:ss yyyy')
                universeID       = '0'
            }
        )
        version   = 5
    }
    [IO.File]::WriteAllText($nullPlayArea, ($chaperone | ConvertTo-Json -Depth 10), (New-Object Text.UTF8Encoding $false))
    Set-Content $nullPlayAreaMark 'made by SteamVR-NullDriver.ps1 -On; -Off removes both'
}

function Read-Settings
{
    return Get-Content $file -Raw | ConvertFrom-Json
}

function Write-Settings($settings)
{
    $json = $settings | ConvertTo-Json -Depth 20
    [IO.File]::WriteAllText($file, $json, (New-Object Text.UTF8Encoding $false))
}

function Get-Section($settings, [string]$name)
{
    if (-not ($settings.PSObject.Properties.Name -contains $name)) {
        $settings | Add-Member -NotePropertyName $name -NotePropertyValue ([pscustomobject]@{})
    }
    return $settings.$name
}

function Set-Key($section, [string]$key, $value)
{
    if ($section.PSObject.Properties.Name -contains $key) {
        $section.$key = $value
    } else {
        $section | Add-Member -NotePropertyName $key -NotePropertyValue $value
    }
}

function Remove-Key($section, [string]$key)
{
    if ($section -and ($section.PSObject.Properties.Name -contains $key)) {
        $section.PSObject.Properties.Remove($key)
    }
}

$settings = Read-Settings
$isOn = $settings.steamvr.forcedDriver -eq 'null'

if (-not $On -and -not $Off) {
    "SteamVR null driver: $(if ($isOn) { 'ON (no headset)' } else { 'off (your headset)' })"
    return
}

if (Get-Process vrserver -ErrorAction SilentlyContinue) {
    throw 'SteamVR is running: close it first (it reads the file as it starts, and writes it as it closes).'
}

if ($On) {
    if ($isOn) {
        'Already on.'
        return
    }
    if (-not (Test-Path $backup)) {
        Copy-Item $file $backup
    }
    $steamvr = Get-Section $settings 'steamvr'
    $null_ = Get-Section $settings 'driver_null'
    # what was there before, null for a key that wasn't
    $before = [ordered]@{}
    foreach ($key in 'forcedDriver', 'requireHmd', 'activateMultipleDrivers') {
        $before["steamvr.$key"] = if ($steamvr.PSObject.Properties.Name -contains $key) { $steamvr.$key } else { $null }
    }
    $before['driver_null.enable'] = if ($null_.PSObject.Properties.Name -contains 'enable') { $null_.enable } else { $null }
    $before | ConvertTo-Json | Set-Content $saved -Encoding utf8

    Set-Key $steamvr 'forcedDriver' 'null'
    Set-Key $steamvr 'requireHmd' $false
    Set-Key $steamvr 'activateMultipleDrivers' $true
    Set-Key $null_ 'enable' $true
    Write-Settings $settings
    Write-NullPlayArea
    'SteamVR null driver ON: SteamVR now starts with no headset. Run with -Off to use your headset again.'
}

if ($Off) {
    if (-not $isOn) {
        'Already off.'
        return
    }
    $before = if (Test-Path $saved) { Get-Content $saved -Raw | ConvertFrom-Json } else { $null }
    $restore = @{
        'steamvr.forcedDriver'            = $before.'steamvr.forcedDriver'
        'steamvr.requireHmd'              = $before.'steamvr.requireHmd'
        'steamvr.activateMultipleDrivers' = $before.'steamvr.activateMultipleDrivers'
        'driver_null.enable'              = $before.'driver_null.enable'
    }
    foreach ($entry in $restore.GetEnumerator()) {
        $sectionName, $key = $entry.Key -split '\.', 2
        $section = $settings.$sectionName
        if ($null -eq $entry.Value) {
            Remove-Key $section $key
        } elseif ($section) {
            Set-Key $section $key $entry.Value
        }
    }
    if ($settings.driver_null -and @($settings.driver_null.PSObject.Properties).Count -eq 0) {
        $settings.PSObject.Properties.Remove('driver_null')
    }
    Write-Settings $settings
    Remove-Item $saved -ErrorAction SilentlyContinue
    if (Test-Path $nullPlayAreaMark) {
        Remove-Item $nullPlayArea, $nullPlayAreaMark -ErrorAction SilentlyContinue
    }
    'SteamVR null driver off: your headset is back.'
}
