#Requires -Version 7.0
param(
    [string]$OutDir = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $repoRoot '_build\visual_verify'
}

$exePath = Join-Path $repoRoot '_build\dev\GlassNote.exe'
if (-not (Test-Path -LiteralPath $exePath)) {
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'dev.ps1') -Preset dev -Targets GlassNote -SkipTests
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

& python (Join-Path $PSScriptRoot 'verify_visuals.py') $OutDir
exit $LASTEXITCODE
