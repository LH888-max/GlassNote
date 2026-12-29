#Requires -Version 7.0
param(
    [switch]$IncludeAsan
)

$ErrorActionPreference = 'Stop'
$scriptDir = $PSScriptRoot

Write-Host "=== [1/3] Static Lint & Hotpath Audit ===" -ForegroundColor Cyan
& pwsh -NoProfile -File (Join-Path $scriptDir 'lint_diff.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== [2/3] Configure (Arch Guards) + Build + CTest (dev) ===" -ForegroundColor Cyan
& pwsh -NoProfile -File (Join-Path $scriptDir 'dev.ps1') -Preset dev
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($IncludeAsan) {
    Write-Host "=== [3/3] Core T1 ASan Verification ===" -ForegroundColor Cyan
    & pwsh -NoProfile -File (Join-Path $scriptDir 'dev.ps1') -Preset asan -Labels t1_core
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} else {
    Write-Host "=== [3/3] ASan Skipped (pass -IncludeAsan to enable) ===" -ForegroundColor DarkGray
}

Write-Host "GATE PASS: all checks, guards, build, and tests green." -ForegroundColor Green
