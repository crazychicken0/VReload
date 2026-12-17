<#
.SYNOPSIS
    Slides a magazine into its gun along the line the game's reload animation slides it (its script's magazine hold), in
    a headless game with devbench's hands, and reports whether it locked onto the line, the hand was placed, and the gun
    filled only once the magazine was home.

.DESCRIPTION
    Run with the game in a save through Start-HeadlessGame.ps1, bManualReload on. The gun is given, drawn and its
    magazine ejected (the magazine release, the primary grip); the offhand takes a magazine from the pouch, then puts it
    at the slide's open end (VReload's magazineSlide state: the wand moved by openWorld - heldWorld), pushes it most of the
    way in (it must not seat), and then home.

.EXAMPLE
    .\Test-MagazineSlide.ps1                    # the 10mm pistol
    .\Test-MagazineSlide.ps1 -Gun 000DF42E    # the combat rifle
#>
param(
    [string]$Gun = '00004822',
    # left out: the gun's own ammo, found by its name
    [string]$Ammo = '',
    [int]$Port = 8931
)

$ErrorActionPreference = 'Stop'
$api = "http://127.0.0.1:$Port/api/tool"
$owner = 'vreload-test'

function Invoke-Devbench([string]$Tool, [hashtable]$Body)
{
    Invoke-RestMethod "$api/$Tool" -Method Post -ContentType application/json -Body ($Body | ConvertTo-Json -Depth 8 -Compress) -TimeoutSec 15
}
function Get-VReloadState { Invoke-Devbench 'vreload' @{ action = 'state' } }
function Send-Console([string]$Command) { Invoke-Devbench 'console' @{ command = $Command } | Out-Null }
function Get-Sub([object]$A, [object]$B) { @(($A[0] - $B[0]), ($A[1] - $B[1]), ($A[2] - $B[2])) }
function Get-Add([object]$A, [object]$B) { @(($A[0] + $B[0]), ($A[1] + $B[1]), ($A[2] + $B[2])) }
function Get-Scaled([object]$A, [double]$S) { @(($A[0] * $S), ($A[1] * $S), ($A[2] * $S)) }
function Get-Length([object]$V) { [math]::Sqrt($V[0] * $V[0] + $V[1] * $V[1] + $V[2] * $V[2]) }

function Set-LeftHand([object]$World, [int]$Ms = 1000)
{
    Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ offhand = @{ world = @($World) } } } | Out-Null
    Start-Sleep -Milliseconds $Ms
}
function Set-LeftGrip([bool]$Down)
{
    $press = if ($Down) { @{ buttons = @('grip'); durationMs = 9000 } } else { @{ stick = @(0, 0); durationMs = 50 } }
    Invoke-Devbench 'input' (@{ action = 'press'; owner = $owner; hand = 'offhand' } + $press) | Out-Null
    Start-Sleep -Milliseconds 150
}

function Find-AmmoForm([string]$Name)
{
    foreach ($line in (Invoke-Devbench 'console' @{ command = "help `"$Name`" 4 AMMO" }).lines) {
        if ($line -match "^AMMO:\s+\(([0-9A-Fa-f]{8})\)\s+'(.*)'$" -and $Matches[2] -eq $Name) { return $Matches[1] }
    }
    return $null
}

Send-Console "player.additem $Gun 1"
Start-Sleep -Milliseconds 800
Send-Console "player.equipitem $Gun"
Start-Sleep -Seconds 2
for ($try = 0; $try -lt 6 -and -not $Ammo; $try++) {
    $name = (Get-VReloadState).weapon.ammo
    if ($name) { $Ammo = Find-AmmoForm $name } else { Start-Sleep -Seconds 1 }
}
if (-not $Ammo) { throw "No ammo form found for '$((Get-VReloadState).weapon.ammo)'." }
Send-Console "player.additem $Ammo 200"
Send-Console 'player.drawweapon'
Start-Sleep -Seconds 2

$hold = Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner }
$token = $hold.controlToken
$ok = $false
try {
    # the gun to the chest, in the offhand's reach
    Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'Chest'; root = 'player'; front = 25 } } } | Out-Null
    Start-Sleep -Seconds 2
    $state = Get-VReloadState
    Write-Host "Weapon: $($state.weapon.name), $($state.weapon.loaded)/$($state.weapon.capacity); slide: $($state.magazineSlide.hasSlide); FRIK: $($state.handPlacement.frik)"
    if (-not $state.magazineSlide.hasSlide) { throw 'This gun has no magazine slide (no hold in its script, or no magazine VReload shows).' }

    Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @('grip'); durationMs = 150 } | Out-Null
    Start-Sleep -Milliseconds 800
    $state = Get-VReloadState
    Write-Host "Ejected: $($state.reload.manualReloadState), loaded $($state.weapon.loaded)"

    $wand = @($state.pouchWorld)
    Set-LeftHand $wand
    Set-LeftGrip $true
    Start-Sleep -Milliseconds 500
    $state = Get-VReloadState
    Write-Host "From the pouch: $($state.reload.manualReloadState); held as the animation holds it: $($state.magazineSlide.heldAsAnimation)"
    if ($state.reload.manualReloadState -ne 'mag in hand') { throw 'No magazine taken from the pouch.' }

    # a point on the slide, out from the seat by a share of its length: the wand moved by where the magazine misses it
    function Move-MagazineTo([double]$Share)
    {
        $s = Get-VReloadState
        $seat = $s.magazineSlide.seatWorld
        $point = Get-Add $seat (Get-Scaled (Get-Sub $s.magazineSlide.openWorld $seat) $Share)
        if ($null -ne $s.magazineSlide.heldWorld) {
            $script:wand = Get-Add $script:wand (Get-Sub $point $s.magazineSlide.heldWorld)
        }
        Set-LeftHand $script:wand
    }

    # to the open end, corrected until the magazine is on the line (the held point stops moving once it locks)
    for ($i = 0; $i -lt 4 -and -not (Get-VReloadState).magazineSlide.on; $i++) {
        Move-MagazineTo 1.0
    }
    $s = Get-VReloadState
    Write-Host ("At the open end: on the slide {0}, {1:N1} of {2:N1} out; hand placed {3}" -f $s.magazineSlide.on, $s.magazineSlide.along, $s.magazineSlide.length, $s.handPlacement.placing)
    # the mag well zone marks where the hand is as the slide starts
    $wellMiss = Get-Length (Get-Sub $script:wand $s.magWellWorld)
    Write-Host ("The controller is {0:N1} from the mag well zone's middle" -f $wellMiss)
    $locked = [bool]$s.magazineSlide.on
    $placed = [bool]$s.handPlacement.placing -or -not $s.handPlacement.frik

    # most of the way in: on the slide, not seated. The held point is frozen while on it: move the wand by the slide
    $seat = $s.magazineSlide.seatWorld
    $open = $s.magazineSlide.openWorld
    $step = Get-Sub $seat $open
    Set-LeftGrip $true
    $script:wand = Get-Add $script:wand (Get-Scaled $step 0.6)
    Set-LeftHand $script:wand
    $s = Get-VReloadState
    Write-Host ("Most of the way: {0}, on {1}, {2:N1} out, loaded {3}" -f $s.reload.manualReloadState, $s.magazineSlide.on, $s.magazineSlide.along, $s.weapon.loaded)
    $notEarly = $s.reload.manualReloadState -eq 'mag in hand' -and [int]$s.weapon.loaded -eq 0

    # home, and a bit past
    $script:wand = Get-Add $script:wand (Get-Scaled $step 0.6)
    Set-LeftHand $script:wand
    $s = Get-VReloadState
    Write-Host ("Home: {0}, loaded {1}/{2}, hand placed {3}" -f $s.reload.manualReloadState, $s.weapon.loaded, $s.weapon.capacity, $s.handPlacement.placing)
    $seated = $s.reload.manualReloadState -eq 'seated' -and [int]$s.weapon.loaded -gt 0
    $released = -not $s.handPlacement.placing
    Set-LeftGrip $false

    $ok = $locked -and $placed -and $notEarly -and $seated -and $released
    Write-Host ($(if ($ok) { 'PASS' } else { 'FAIL' }) + ": locked $locked, hand placed $placed, not seated early $notEarly, seated $seated, hand released $released")
}
finally {
    Invoke-Devbench 'input' @{ action = 'stop'; owner = $owner; controlToken = $token } | Out-Null
}
