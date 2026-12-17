<#
.SYNOPSIS
    Runs Test-ScriptedReload.ps1 for every gun that has a reload script (data\mod\F4SE\Plugins\VReload\Reloads), in a
    headless game already in a save, and prints a line for each: PASS when the reload ran every step and the gun is
    full.

.EXAMPLE
    .\Test-AllScriptedReloads.ps1                    # every gun
    .\Test-AllScriptedReloads.ps1 -Filter Gamma      # the scripts whose file name has the text
#>
param(
    [string]$Filter = '',
    [string[]]$Skip = @(),
    [int]$TimeoutSeconds = 90,
    [string]$Log = ''
)

$ErrorActionPreference = 'Continue'
$folder = Join-Path $PSScriptRoot '..\..\data\mod\F4SE\Plugins\VReload\Reloads'
$test = Join-Path $PSScriptRoot 'Test-ScriptedReload.ps1'
$results = @()
foreach ($file in Get-ChildItem $folder -Filter *.json | Where-Object { $_.Name -like "*$Filter*" }) {
    $script = Get-Content $file.FullName -Raw | ConvertFrom-Json
    if ($Skip -contains $script.formId) {
        continue
    }
    Write-Host "== $($script.gun) ($($script.formId)), $($script.steps.Count) steps"
    $output = & powershell -NoProfile -ExecutionPolicy Bypass -File $test -Gun $script.formId -TimeoutSeconds $TimeoutSeconds 2>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host "   $_" }
    $result = $output | Where-Object { $_ -like 'RESULT *' } | Select-Object -Last 1
    if (-not $result) {
        $error1 = $output | Where-Object { $_ -match 'Exception|error|throw|No ammo' } | Select-Object -First 1
        $result = "RESULT $($script.formId) ERROR '$($script.gun)' $error1"
    }
    $results += $result
    if ($Log) {
        Add-Content -Path $Log -Value $result
    }
}
Write-Host ''
$results | ForEach-Object { Write-Host $_ }
