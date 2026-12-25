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
    # left out: the gun's own ammo, found by its name
    [string]$Ammo = '',
    [int]$TimeoutSeconds = 60,
    [int]$Port = 8931,
    # close the gun's closing steps with a flick of the gun hand (tipped up), not the offhand (with fFlickSpeed lowered:
    # a pose turns the hand in about a second)
    [switch]$Flick,
    # close the gun's last step with a slap of the open offhand, no grip (a laser rifle's latch, its step's "slap")
    [switch]$Slap,
    # cock a revolver's hammer (this part of the gun) at the end of the reload with the gun hand's stick, not the offhand
    [string]$StickAt = '',
    # print how far the palm misses each target
    [switch]$ShowMiss,
    # a magazine gun's own reload (bScriptedReloads on, bScriptedReloadsForMagazines off) after it's fired dry: eject,
    # a magazine from the pouch seated at the mag well, then the charging handle its script asks for
    [switch]$DryMagazine,
    # a bolt action's bolt worked after a shot: one shot, a second pull that mustn't fire, the bolt cycled as the state
    # asks, then a shot that must
    [switch]$BoltCycle,
    # the gun hand's button that releases the magazine: a beside ROCK (bRockReloadButton), else grip
    [string]$EjectButton = 'grip'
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

# a menu a legendary gun opens when it's picked up (the examine menu) is closed
function Close-BlockingMenus
{
    $open = (Invoke-Devbench 'menu' @{ action = 'list' }).openMenus
    foreach ($name in @('ExamineMenu', 'ContainerMenu', 'BarterMenu', 'MessageBoxMenu', 'LockpickingMenu', 'BookMenu', 'TerminalMenu')) {
        if ($open -contains $name) {
            Invoke-Devbench 'menu' @{ action = 'close'; name = $name } | Out-Null
            Start-Sleep -Milliseconds 800
        }
    }
}

# the gun's ammo by its name: the console's help lists forms of a type whose name has the text
function Find-AmmoForm([string]$Name)
{
    $lines = (Invoke-Devbench 'console' @{ command = "help `"$Name`" 4 AMMO" }).lines
    foreach ($line in $lines) {
        if ($line -match "^AMMO:\s+\(([0-9A-Fa-f]{8})\)\s+'(.*)'$" -and $Matches[2] -eq $Name) {
            return $Matches[1]
        }
    }
    return $null
}

# the gun, its ammo, drawn and empty
Send-Console "player.additem $Gun 1"
Start-Sleep -Milliseconds 800
Close-BlockingMenus
Send-Console "player.equipitem $Gun"
Start-Sleep -Seconds 2
Close-BlockingMenus
if (-not $Ammo) {
    # the state can lag the equip by a moment: its ammo name is empty until it catches up
    for ($try = 0; $try -lt 6 -and -not $Ammo; $try++) {
        $name = (Get-VReloadState).weapon.ammo
        if ($name) { $Ammo = Find-AmmoForm $name } else { Start-Sleep -Seconds 1 }
    }
    if (-not $Ammo) {
        # a gun whose ammo the player has none of shows no name: the script's ammo, every form of that name (the flamers'
        # fuels share one), and the gun equipped again
        $script = Get-ChildItem (Join-Path $PSScriptRoot "..\..\data\mod\F4SE\Plugins\VReload\Reloads\$Gun*.json") | Select-Object -First 1
        $name = if ($script) { ([IO.File]::ReadAllText($script.FullName) | ConvertFrom-Json).ammo }
        foreach ($line in $(if ($name) { (Invoke-Devbench 'console' @{ command = "help `"$name`" 4 AMMO" }).lines })) {
            if ($line -match "^AMMO:\s+\(([0-9A-Fa-f]{8})\)\s+'(.*)'$" -and $Matches[2] -eq $name) {
                $Ammo = $Matches[1]
                Send-Console "player.additem $Ammo 200"
            }
        }
        Send-Console "player.equipitem $Gun"
        Start-Sleep -Seconds 2
    }
    if (-not $Ammo) {
        throw "No ammo form found named '$((Get-VReloadState).weapon.ammo)'."
    }
}
Send-Console "player.additem $Ammo 200"
Send-Console 'player.drawweapon'
Start-Sleep -Seconds 2
$state = Get-VReloadState
Write-Host "Weapon: $($state.weapon.name), $($state.weapon.loaded)/$($state.weapon.capacity) $($state.weapon.ammo)"
if (-not $state.weapon.equipped) {
    throw 'No weapon equipped: the console commands did not take.'
}

# each step as the state asks for it, until the reload (or the bolt cycle) ends or the time is up: the last step reached
function Complete-Steps([int]$Seconds)
{
    $deadline = (Get-Date).AddSeconds($Seconds)
    $lastStep = -1
    $lastMiss = $null
    $gunIn = $false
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
        if ($s.gunHand) {
            # a lever: the offhand holds the gun ahead, and the gun hand goes toward it and back
            if (-not $s.steadied) {
                Set-LeftGrip $false
                if ($null -eq $handWorld) { $handWorld = $s.palmWorld }
                $handWorld = Get-Add $handWorld (Get-Sub $s.targetWorld $s.palmWorld)
                Set-LeftHand $handWorld
                continue
            }
            foreach ($front in $(if ($s.closes) { @(26) } else { @(26, 40) })) {
                Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'hmdNode'; front = $front } } } | Out-Null
                Start-Sleep -Milliseconds 1500
                $now = (Get-VReloadState).scriptedReload
                Write-Host ("  the gun hand {0} ahead: step {1} at {2:P0}, steadied {3}" -f $front, $now.step, $now.progress, $now.steadied)
            }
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
        if ($Slap -and $s.closes -and -not $s.grabbed) {
            Write-Host '  slapping it, the hand open'
            Set-LeftGrip $false
            $handWorld = if ($null -eq $handWorld) { $s.palmWorld } else { $handWorld }
            # under the part, put right once, then up past it
            foreach ($try in 1, 2) {
                $s = (Get-VReloadState).scriptedReload
                $handWorld = Get-Add $handWorld (Get-Sub (Get-Add $s.targetWorld @(0, 0, -14)) $s.palmWorld)
                Set-LeftHand $handWorld
            }
            $handWorld = Get-Add $handWorld @(0, 0, 26)
            Set-LeftHand $handWorld
            continue
        }
        if ($StickAt -and $s.driver -eq $StickAt -and $s.closes) {
            Write-Host "  the stick back, hidden from the game: $($state.hammer.inputHidden)"
            Set-LeftGrip $false
            Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; stick = @(0, -1); durationMs = 400 } | Out-Null
            Start-Sleep -Milliseconds 900
            continue
        }
        # a slide pulled back: let go, and its spring does the rest
        if ($s.letGo) {
            Set-LeftGrip $false
            continue
        }
        # the wand goes where the palm should be: the palm sits a little off the wand, so move by the palm's miss
        $miss = Get-Sub $s.targetWorld $s.palmWorld
        if ($ShowMiss) { Write-Host ("  palm misses the target by {0:N1} (palm {1:N0},{2:N0},{3:N0})" -f (Get-Length $miss), $s.palmWorld[0], $s.palmWorld[1], $s.palmWorld[2]) }
        if ($null -eq $handWorld) {
            $handWorld = $s.palmWorld
        }
        # out of reach (the hand stops closing in): the gun comes in to the body, as a player would bring it
        $missLength = Get-Length $miss
        if ($null -ne $lastMiss -and $missLength -gt 20 -and [math]::Abs($missLength - $lastMiss) -lt 3 -and -not $gunIn) {
            Write-Host '  out of reach: bringing the gun in'
            Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner; hands = @{ primary = @{ node = 'Chest'; root = 'player'; front = 15 } } } | Out-Null
            Start-Sleep -Milliseconds 1200
            $gunIn = $true
            $handWorld = $null
            $lastMiss = $null
            continue
        }
        $lastMiss = $missLength
        $handWorld = Get-Add $handWorld $miss
        if (-not $s.grabbed -and $s.kind -eq 'move' -and (Get-Length $miss) -lt 6.0) {
            # at the part: take it (a fresh squeeze)
            Set-LeftGrip $false
            Set-LeftGrip $true
            continue
        }
        Set-LeftHand $handWorld
    }
    return $lastStep
}

# take over the hands in the ready pose, and press the magazine release (the primary grip)
$hold = Invoke-Devbench 'input' @{ action = 'pose'; owner = $owner }
$token = $hold.controlToken
if ($DryMagazine) {
    # fired dry, a shot at a time
    for ($shot = 0; $shot -lt 80 -and (Get-VReloadState).weapon.loaded -gt 0; $shot++) {
        Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @('trigger'); durationMs = 80 } | Out-Null
        Start-Sleep -Milliseconds 300
        # a bolt action: its bolt worked before the next shot
        if ((Get-VReloadState).scriptedReload.cycling) {
            Complete-Steps 30 | Out-Null
            Set-LeftGrip $false
        }
    }
    Start-Sleep -Milliseconds 800
    $state = Get-VReloadState
    Write-Host "Fired dry: $($state.weapon.loaded) left, slide locked back: $($state.scriptedReload.boltLockedBack)"
}
function Send-Shot([int]$HoldMs = 80)
{
    Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @('trigger'); durationMs = $HoldMs } | Out-Null
    Start-Sleep -Milliseconds ($HoldMs + 820)
}
if ($BoltCycle) {
    $before = (Get-VReloadState).weapon.loaded
    Send-Shot
    $state = Get-VReloadState
    $cycleStarted = $state.scriptedReload.running -and $state.scriptedReload.cycling
    $afterShot = $state.weapon.loaded
    Send-Shot
    $heldBack = (Get-VReloadState).weapon.loaded -eq $afterShot
    Write-Host "Bolt cycle: $before -> $afterShot after a shot, cycle started: $cycleStarted, a second pull held back: $heldBack"
} else {
    # the game doesn't reload a full gun, and beside ROCK the release is its reload: a shot first
    if ($EjectButton -ne 'grip' -and -not $DryMagazine) {
        $full = (Get-VReloadState).weapon.loaded
        Send-Shot
        # a gun that spins up first
        if ((Get-VReloadState).weapon.loaded -eq $full) { Send-Shot 2500 }
        Start-Sleep -Seconds 1
    }
    Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @($EjectButton); durationMs = 150 } | Out-Null
    Start-Sleep -Milliseconds 500
}
# a gun without a magazine to change (one that breaks open) is already at its first step
if ($DryMagazine -and -not (Get-VReloadState).scriptedReload.running) {
    $state = Get-VReloadState
    Write-Host "Magazine reload: $($state.reload.manualReloadState), slide locked back: $($state.scriptedReload.boltLockedBack)"
    $wand = @($state.pouchWorld)
    Set-LeftHand $wand
    Set-LeftGrip $true
    Start-Sleep -Milliseconds 500
    $state = Get-VReloadState
    Write-Host "Magazine reload: $($state.reload.manualReloadState)"
    if ($state.magazineSlide.hasSlide) {
        # a gun whose magazine slides in (its script's hold): onto the line's open end, then pushed home along it
        for ($try = 0; $try -lt 4 -and -not (Get-VReloadState).magazineSlide.on; $try++) {
            $s = (Get-VReloadState).magazineSlide
            if ($null -ne $s.heldWorld) { $wand = Get-Add $wand (Get-Sub $s.openWorld $s.heldWorld) }
            Set-LeftHand $wand
        }
        $s = (Get-VReloadState).magazineSlide
        $push = Get-Sub $s.seatWorld $s.openWorld
        # and further: the slide catches a magazine from a little beyond its open end
        $far = 1.2 + 9 / [math]::Max(1, [math]::Sqrt($push[0] * $push[0] + $push[1] * $push[1] + $push[2] * $push[2]))
        $wand = Get-Add $wand @(($push[0] * $far), ($push[1] * $far), ($push[2] * $far))
        Set-LeftHand $wand
    } else {
        for ($try = 0; $try -lt 4 -and -not (Get-VReloadState).scriptedReload.running; $try++) {
            Set-LeftHand (Get-VReloadState).magWellWorld
        }
    }
    $state = Get-VReloadState
    Write-Host "Magazine reload: $($state.reload.manualReloadState), loaded $($state.weapon.loaded), charging handle running: $($state.scriptedReload.running)"
    Set-LeftGrip $false
}

$lastStep = Complete-Steps $TimeoutSeconds
# the state is a frame behind the reload's end
Start-Sleep -Milliseconds 300

$state = Get-VReloadState
# a gun loaded a round at a time may end with one in the chamber, the others put in whenever the player likes: a round from the
# pouch starts it again
for ($round = 0; $DryMagazine -and $round -lt 12 -and -not $state.scriptedReload.running -and $state.weapon.loaded -gt 0 -and $state.weapon.loaded -lt $state.weapon.capacity; $round++) {
    $had = $state.weapon.loaded
    Set-LeftGrip $false
    Set-LeftHand $state.pouchWorld
    Set-LeftGrip $true
    Start-Sleep -Milliseconds 400
    $started = (Get-VReloadState).scriptedReload.running
    $topStep = Complete-Steps 40
    Start-Sleep -Milliseconds 300
    $state = Get-VReloadState
    Write-Host "Topping up: started $started, $had -> $($state.weapon.loaded)"
    if ($state.weapon.loaded -le $had) { break }
    $lastStep = [math]::Max($lastStep, $topStep)
}
Write-Host ("Reload {0}; loaded {1}/{2}" -f ($(if ($state.scriptedReload.running) { 'still running (timed out)' } else { 'ended' })), $state.weapon.loaded, $state.weapon.capacity)
$passed = -not $state.scriptedReload.running -and $state.weapon.loaded -eq $state.weapon.capacity -and $lastStep -gt 0
if ($BoltCycle) {
    $cycled = $state.weapon.loaded
    Set-LeftGrip $false
    Send-Shot
    $firesAgain = (Get-VReloadState).weapon.loaded -eq $cycled - 1
    Write-Host "Bolt cycle: $cycled rounds after the cycle (want $afterShot), fires again: $firesAgain"
    # the release works once the bolt is worked (the steps end), on a gun that is neither full nor empty
    Complete-Steps $TimeoutSeconds | Out-Null
    Set-LeftGrip $false
    Start-Sleep -Seconds 1
    Invoke-Devbench 'input' @{ action = 'press'; owner = $owner; hand = 'primary'; buttons = @($EjectButton); durationMs = 150 } | Out-Null
    Start-Sleep -Milliseconds 1200
    $after = Get-VReloadState
    Write-Host "Release after the cycle: $($after.reload.manualReloadState), step-by-step reload running: $($after.scriptedReload.running)"
    $passed = $cycleStarted -and $heldBack -and -not $state.scriptedReload.running -and $cycled -eq $afterShot -and $afterShot -eq $before - 1 -and $firesAgain -and $lastStep -gt 0
}
Write-Host ("RESULT {0} {1} '{2}' loaded {3}/{4}, reached step {5}" -f $Gun, $(if ($passed) { 'PASS' } else { 'FAIL' }), $state.weapon.name, $state.weapon.loaded, $state.weapon.capacity, $lastStep)
if ($token) {
    Invoke-Devbench 'input' @{ action = 'stop'; owner = $owner; controlToken = $token } | Out-Null
}
