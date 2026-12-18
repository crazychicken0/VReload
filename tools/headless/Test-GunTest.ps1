<#
.SYNOPSIS
    Checks the gun test (bTestAllGuns) in a headless game: a gun lent, the next one by the button, a jump by its number,
    and the inventory put back after each (VReload's log says whether it was).

.DESCRIPTION
    Run with the game already in a save through Start-HeadlessGame.ps1. It sets the keys in the user's VReload.toml, which
    the mod reads live, and leaves bTestAllGuns off and iTestGunNumber at 1.
#>
param(
    # how many guns to go through by the button, and the gun jumped to after
    [int]$Guns = 3,
    [int]$JumpTo = 20,
    [int]$Port = 8931
)

$ErrorActionPreference = 'Stop'
$api = "http://127.0.0.1:$Port/api/tool"
$config = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Fallout4VR\Mods_Config\VReload\VReload.toml'

function Get-GunTest
{
    (Invoke-RestMethod "$api/vreload" -Method Post -ContentType application/json -Body '{"action":"state"}' -TimeoutSec 15)
}

function Set-ConfigKey([string]$Key, [string]$Value)
{
    $text = [IO.File]::ReadAllText($config)
    if ($text -notmatch "(?m)^$Key = ") { throw "$Key isn't in $config" }
    [IO.File]::WriteAllText($config, ($text -replace "(?m)^$Key = [^\r\n]*", "$Key = $Value"))
}

# the test's state once it says so, or as it is after a while
function Wait-GunTest([scriptblock]$Until, [int]$Seconds = 20)
{
    $deadline = (Get-Date).AddSeconds($Seconds)
    do {
        Start-Sleep -Milliseconds 500
        $state = Get-GunTest
    } while (-not (& $Until $state) -and (Get-Date) -lt $deadline)
    $state
}

# a press needs the hands held: taken in the ready pose, and let go at the end
$owner = 'vreload-guntest'
function Invoke-Input([hashtable]$Body)
{
    Invoke-RestMethod "$api/input" -Method Post -ContentType application/json -Body (($Body + @{ owner = $owner }) | ConvertTo-Json -Depth 6 -Compress) -TimeoutSec 15
}

$passed = $true
$token = (Invoke-Input @{ action = 'pose' }).controlToken
try {
    Set-ConfigKey 'iTestGunNumber' '1'
    Set-ConfigKey 'bTestAllGuns' 'true'
    for ($gun = 1; $gun -le $Guns; $gun++) {
        $state = Wait-GunTest { param($s) $s.gunTest.ready -and $s.gunTest.number -eq $gun }
        $ok = $state.gunTest.ready -and $state.gunTest.number -eq $gun -and $state.weapon.name -eq $state.gunTest.gun
        $passed = $passed -and $ok
        Write-Host "Gun $($state.gunTest.number) of $($state.gunTest.count): $($state.gunTest.gun); in hand: $($state.weapon.name) $($state.weapon.loaded)/$($state.weapon.capacity) ($ok)"
        # a shot fired: the rounds gone aren't taken from the player's own
        Invoke-Input @{ action = 'press'; hand = 'primary'; buttons = @('trigger'); durationMs = 150 } | Out-Null
        Start-Sleep -Milliseconds 1500
        Write-Host "  after a shot: $((Get-GunTest).weapon.loaded) loaded"
        if ($gun -lt $Guns) {
            Invoke-Input @{ action = 'press'; hand = 'offhand'; buttons = @('thumbstick'); durationMs = 1000 } | Out-Null
        }
    }
    Set-ConfigKey 'iTestGunNumber' "$JumpTo"
    $state = Wait-GunTest { param($s) $s.gunTest.ready -and $s.gunTest.number -eq $JumpTo }
    $ok = $state.gunTest.ready -and $state.gunTest.number -eq $JumpTo
    $passed = $passed -and $ok
    Write-Host "Jumped to gun $($state.gunTest.number): $($state.gunTest.gun); in hand: $($state.weapon.name) ($ok)"
} finally {
    Set-ConfigKey 'bTestAllGuns' 'false'
    $state = Wait-GunTest { param($s) -not $s.gunTest.running }
    Set-ConfigKey 'iTestGunNumber' '1'
    if ($token) { Invoke-Input @{ action = 'stop'; controlToken = $token } | Out-Null }
}
$passed = $passed -and -not $state.gunTest.running
Write-Host "RESULT gun test $(if ($passed) { 'PASS' } else { 'FAIL' }); in hand after: $($state.weapon.name)"
