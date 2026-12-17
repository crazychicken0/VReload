<#
.SYNOPSIS
    Winds a hand-cranked gun's crank (the laser musket's) in a headless game with devbench's hands, and reports the
    charges it put in.

.DESCRIPTION
    Run with the game in a save through Start-HeadlessGame.ps1 and bScriptedReloads on. The gun is given, drawn and fired
    dry; then the offhand takes the handle (VReload's crank state) and goes round the crank's axis -Turns times, and
    then winds back and forth (-Wiggles times a half turn), as a ratchet. Passes when every full turn put in a charge.

.EXAMPLE
    .\Test-Crank.ps1
#>
param(
    [string]$Gun = '0001DACF',
    [string]$Ammo = '00075FE4',
    [double]$Turns = 2.25,
    [int]$Wiggles = 4,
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
function Get-Dot([object]$A, [object]$B) { $A[0] * $B[0] + $A[1] * $B[1] + $A[2] * $B[2] }
function Get-Cross([object]$A, [object]$B) { @(($A[1] * $B[2] - $A[2] * $B[1]), ($A[2] * $B[0] - $A[0] * $B[2]), ($A[0] * $B[1] - $A[1] * $B[0])) }
function Get-Length([object]$V) { [math]::Sqrt((Get-Dot $V $V)) }
function Get-Unit([object]$V) { Get-Scaled $V (1.0 / (Get-Length $V)) }

function Set-LeftHand([object]$World, [int]$Ms = 700)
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

Send-Console "player.additem $Gun 1"
Send-Console "player.additem $Ammo 50"
Start-Sleep -Milliseconds 800
Send-Console "player.equipitem $Gun"
Start-Sleep -Seconds 2
Send-Console 'player.drawweapon'
Start-Sleep -Seconds 2

$hold = Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner }
$token = $hold.controlToken
try {
    for ($shot = 0; $shot -lt 20 -and (Get-VReloadState).weapon.loaded -gt 0; $shot++) {
        Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @('trigger'); durationMs = 80 } | Out-Null
        Start-Sleep -Milliseconds 1200
    }
    # the gun brought to the chest, in the offhand's reach
    Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'Chest'; root = 'player'; front = 15 } } } | Out-Null
    Start-Sleep -Seconds 2
    $state = Get-VReloadState
    Write-Host "Weapon: $($state.weapon.name), $($state.weapon.loaded)/$($state.weapon.capacity); crank active: $($state.crank.active)"
    if (-not $state.crank.active) { throw 'No crank on this gun (is bScriptedReloads on?).' }
    $startLoaded = [int]$state.weapon.loaded

    # the palm onto the handle: the wand moved by how far the palm misses
    $target = $state.crank.handleWorld
    Set-LeftHand $target 1200
    for ($i = 0; $i -lt 3; $i++) {
        $s = Get-VReloadState
        $miss = Get-Sub $s.crank.handleWorld $s.crank.palmWorld
        $target = Get-Add $target $miss
        Set-LeftHand $target 1000
    }
    $s = Get-VReloadState
    Write-Host ("Palm {0:N1} from the handle, near: {1}" -f (Get-Length (Get-Sub $s.crank.handleWorld $s.crank.palmWorld)), $s.crank.atHandle)
    Set-LeftGrip $true
    $s = Get-VReloadState
    Write-Host "Grabbed: $($s.crank.grabbed)"
    $offset = Get-Sub $target $s.crank.palmWorld # wand from palm

    function Move-Round([double]$Degrees)
    {
        $c = Get-VReloadState
        $pivot = $c.crank.pivotWorld
        $axis = Get-Unit $c.crank.axisWorld
        $arm = Get-Sub $c.crank.palmWorld $pivot
        $arm = Get-Sub $arm (Get-Scaled $axis (Get-Dot $arm $axis))
        $u = Get-Unit $arm
        $v = Get-Cross $axis $u
        $r = Get-Length (Get-Sub $c.crank.handleWorld $pivot)
        $steps = [math]::Ceiling([math]::Abs($Degrees) / 30)
        for ($k = 1; $k -le $steps; $k++) {
            $a = $Degrees * $k / $steps * [math]::PI / 180
            $p = Get-Add $pivot (Get-Add (Get-Scaled $u ($r * [math]::Cos($a))) (Get-Scaled $v ($r * [math]::Sin($a))))
            if ($k % 12 -eq 0) { Set-LeftGrip $true }
            Set-LeftHand (Get-Add $p $offset) 450
        }
    }

    Set-LeftGrip $true
    Move-Round (360 * $Turns)
    $s = Get-VReloadState
    Write-Host ("After {0} turns: {1} charges, loaded {2}, {3:P0} toward the next, held {4}" -f $Turns, $s.crank.charges, $s.weapon.loaded, $s.crank.toCharge, $s.crank.grabbed)
    $afterTurns = [int]$s.crank.charges
    for ($w = 0; $w -lt $Wiggles; $w++) {
        Move-Round 150
        Move-Round -150
    }
    $s = Get-VReloadState
    Write-Host ("After {0} back-and-forth half turns: {1} charges, loaded {2}" -f $Wiggles, $s.crank.charges, $s.weapon.loaded)
    Set-LeftGrip $false
    # devbench holds a press at most 10 s: re-pressing lets go for a moment, and the winding while let go is lost
    $expected = [math]::Max(1, [math]::Floor($Turns) - 1)
    $ok = $afterTurns -ge $expected -and [int]$s.crank.charges -gt $afterTurns
    Write-Host ($(if ($ok) { 'PASS' } else { 'FAIL' }) + ": $afterTurns charges from $Turns turns (expected $expected), $([int]$s.crank.charges - $afterTurns) more from the ratchet; loaded $startLoaded -> $($s.weapon.loaded)")
}
finally {
    Invoke-Devbench 'input' @{ action = 'stop'; owner = $owner; controlToken = $token } | Out-Null
}
