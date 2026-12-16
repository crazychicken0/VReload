<#
.SYNOPSIS
    Launches Fallout 4 VR through F4SEVR after making sure Fallout4_VR.esm loads right after Fallout4.esm.

.DESCRIPTION
    MO2 leaves Fallout4_VR.esm out of plugins.txt (it treats it as a primary plugin), and Fallout 4 VR then loads it
    after every other plugin. Engine code that expects VR forms at load index 01 then finds another plugin's forms or
    nothing, and the game crashes (seen as a null read in the wand HUD while starting a new game).

    Run this from MO2 as an executable, so it runs after MO2 writes plugins.txt and inside MO2's virtual file system:
    it adds "*Fallout4_VR.esm" as the first plugin entry, then starts f4sevr_loader.exe and waits for it.

.PARAMETER PluginsTxt
    The MO2 profile's plugins.txt, e.g. %LOCALAPPDATA%\ModOrganizer\Fallout 4 VR\profiles\Default\plugins.txt

.PARAMETER GameDir
    The Fallout 4 VR install folder (the one with f4sevr_loader.exe).
#>
param(
    [Parameter(Mandatory = $true)][string]$PluginsTxt,
    [Parameter(Mandatory = $true)][string]$GameDir
)

$ErrorActionPreference = 'Stop'
$logFile = Join-Path $env:TEMP 'Launch-FO4VR.log'
function Write-Log([string]$msg) { "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') $msg" | Add-Content -Path $logFile -Encoding utf8 }

try {
    $entry = '*Fallout4_VR.esm'
    $lines = @()
    if (Test-Path $PluginsTxt) { $lines = [IO.File]::ReadAllLines($PluginsTxt) }

    # keep leading comments, then the VR master, then every other plugin (without any old copy of the VR master)
    $comments = @($lines | Where-Object { $_ -match '^\s*#' })
    $plugins = @($lines | Where-Object { $_ -notmatch '^\s*#' -and $_ -notmatch '^\s*$' -and $_ -notmatch '^\*?Fallout4_VR\.esm$' })
    $out = $comments + @($entry) + $plugins

    if (($lines -join "`n") -ne ($out -join "`n")) {
        [IO.File]::WriteAllText($PluginsTxt, (($out -join "`r`n") + "`r`n"), (New-Object Text.UTF8Encoding $false))
        Write-Log "Added $entry to '$PluginsTxt'"
    } else {
        Write-Log "'$PluginsTxt' already starts with $entry"
    }

    $loader = Join-Path $GameDir 'f4sevr_loader.exe'
    Write-Log "Starting '$loader'"
    Start-Process -FilePath $loader -WorkingDirectory $GameDir -Wait
    Write-Log 'Loader exited'
} catch {
    Write-Log "ERROR: $_"
    throw
}
