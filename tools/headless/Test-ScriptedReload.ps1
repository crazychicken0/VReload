<#
.SYNOPSIS
    Drives one gun's step-by-step reload (bScriptedReloads) in a headless game, with devbench's hands: the magazine
    release, then each step as VReload's devbench state asks for it, and reports whether the gun refilled.

.DESCRIPTION
    Run with the game already in a save through Start-HeadlessGame.ps1, and bScriptedReloads on in the user's config.
    The script gives the player the gun and its ammo through the console, draws it, empties it, presses the magazine
    release (the primary grip), and then each frame of the test reads VReload's state:
      - a step that wants ammo from the pouch: the offhand goes to the pouch and squeezes grip;
      - any other step: the offhand goes where the state's targetWorld says (the part to take, the path's end, the
        port), corrected by where its palm is against where devbench put the wand, holding grip while it moves.
    It stops when the reload ends, or after -TimeoutSeconds, and prints what each step did.

.EXAMPLE
    .\Test-ScriptedReload.ps1 -Gun 0009983B -Ammo 00075FE4     # the Laser rifle with fusion cells
#>
param(
    [string]$Gun = '0009983B',
    [string]$Ammo = '00075FE4',
    [int]$TimeoutSeconds = 60,
    [int]$Port = 8931,
    # close the gun's closing steps with a flick of the gun hand (tipped up), not the offhand (with fFlickSpeed lowered:
    # a pose turns the hand in about a second)
    [switch]$Flick
)

$ErrorActionPreference = 'Stop'
$api = "http://127.0.0.1:$Port/api/tool"
$owner = 'vreload-test'

function Invoke-Devbench([string]$Tool, [hashtable]$Body)
{
    Invoke-RestMethod "$api/$Tool" -Method Post -ContentType application/json -Body ($Body | ConvertTo-Json -Depth 8 -Compress) -TimeoutSec 15
}

function Get-VReloadState
{
    Invoke-Devbench 'vreload' @{ action = 'state' }
}

function Send-Console([string]$Command)
{
    Invoke-Devbench 'console' @{ command = $Command } | Out-Null
}

# the offhand to a world point; a pose arrives in about a second
function Set-LeftHand([object]$World)
{
    Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ offhand = @{ world = @($World) } } } | Out-Null
    Start-Sleep -Milliseconds 1200
}

# the offhand's grip squeezed and held (a part taken, ammo held), or let go
function Set-LeftGrip([bool]$Down)
{
    # a new press on a hand replaces the one it holds: a centered stick lets the grip go
    $press = if ($Down) { @{ buttons = @('grip'); durationMs = 8000 } } else { @{ stick = @(0, 0); durationMs = 50 } }
    Invoke-Devbench 'input' (@{ action = 'press'; owner = $owner; hand = 'offhand' } + $press) | Out-Null
    Start-Sleep -Milliseconds 150
}

function Get-Sub([object]$A, [object]$B) { @(($A[0] - $B[0]), ($A[1] - $B[1]), ($A[2] - $B[2])) }
function Get-Add([object]$A, [object]$B) { @(($A[0] + $B[0]), ($A[1] + $B[1]), ($A[2] + $B[2])) }
function Get-Length([object]$V) { [math]::Sqrt($V[0] * $V[0] + $V[1] * $V[1] + $V[2] * $V[2]) }

# the gun, its ammo, drawn and empty
Send-Console "player.additem $Gun 1"
Send-Console "player.additem $Ammo 200"
Send-Console "player.equipitem $Gun"
Start-Sleep -Seconds 2
Send-Console 'player.drawweapon'
Start-Sleep -Seconds 2
$state = Get-VReloadState
Write-Host "Weapon: $($state.weapon.name), $($state.weapon.loaded)/$($state.weapon.capacity) $($state.weapon.ammo)"
if (-not $state.weapon.equipped) {
    throw 'No weapon equipped: the console commands did not take.'
}

# take over the hands in the ready pose, and press the magazine release (the primary grip)
$hold = Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner }
$token = $hold.controlToken
Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @('grip'); durationMs = 150 } | Out-Null
Start-Sleep -Milliseconds 500

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
$lastStep = -1
$handWorld = $null
while ((Get-Date) -lt $deadline) {
    $state = Get-VReloadState
    $s = $state.scriptedReload
    if (-not $s.running) {
        break
    }
    if ($s.step -ne $lastStep) {
        Write-Host ("Step {0}/{1}: {2} {3}" -f $s.step, $s.steps, $s.kind, $s.driver)
        $lastStep = $s.step
    }
    if ($s.wantsPouch) {
        if ($null -eq $state.pouchWorld) {
            throw 'The reload wants ammo from the pouch, but the state has no pouchWorld.'
        }
        Set-LeftGrip $false
        Set-LeftHand $state.pouchWorld
        $handWorld = @($state.pouchWorld)
        Set-LeftGrip $true
        Start-Sleep -Milliseconds 300
        continue
    }
    if ($Flick -and $s.closes -and -not $s.grabbed) {
        Write-Host '  flicking the gun up'
        Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'hmdNode'; front = 40; pitch = 75 } } } | Out-Null
        Start-Sleep -Milliseconds 1200
        Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'hmdNode'; front = 40; pitch = 0 } } } | Out-Null
        Start-Sleep -Milliseconds 1200
        continue
    }
    # the wand goes where the palm should be: the palm sits a little off the wand, so move by the palm's miss
    $miss = Get-Sub $s.targetWorld $s.palmWorld
    if ($null -eq $handWorld) {
        $handWorld = $s.palmWorld
    }
    $handWorld = Get-Add $handWorld $miss
    if (-not $s.grabbed -and $s.kind -eq 'move' -and (Get-Length $miss) -lt 6.0) {
        # at the part: take it (a fresh squeeze)
        Set-LeftGrip $false
        Set-LeftGrip $true
        continue
    }
    Set-LeftHand $handWorld
}

$state = Get-VReloadState
Write-Host ("Reload {0}; loaded {1}/{2}" -f ($(if ($state.scriptedReload.running) { 'still running (timed out)' } else { 'ended' })), $state.weapon.loaded, $state.weapon.capacity)
if ($token) {
    Invoke-Devbench 'input' @{ action = 'stop'; owner = $owner; controlToken = $token } | Out-Null
}
