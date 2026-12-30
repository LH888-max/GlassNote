#Requires -Version 7.0
param(
    [ValidateSet('dev', 'real-window', 'asan')]
    [string]$Preset = 'dev',
    [string[]]$Targets = @(),
    [string]$Labels = '',
    [string]$TestRegex = '',
    [switch]$Affected,
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Import-Module (Join-Path $PSScriptRoot 'toolchain_env.psm1') -Force

# Fast affected-scope routing: avoids unnecessary rebuilds & tests during rapid iteration
if ($Affected -and (Test-Path -LiteralPath (Join-Path $repoRoot '.git'))) {
    $changed = @(& git -C $repoRoot status --porcelain 2>$null | ForEach-Object {
        if ($_.Length -gt 3) { $_.Substring(3).Trim().Replace('\', '/') }
    } | Where-Object { $_ })
    if ($changed.Count -gt 0) {
        $onlyDocs = ($changed | Where-Object { $_ -notmatch '(\.md$|\.gitignore$|\.editorconfig$|\.clang-format$)' }).Count -eq 0
        if ($onlyDocs) {
            Write-Host "==> Affected: docs/config only -> running fast lint_diff (<0.5s)" -ForegroundColor Cyan
            & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'lint_diff.ps1')
            exit $LASTEXITCODE
        }
        $onlyCore = ($changed | Where-Object { $_ -notmatch '^(src/|tests/t1_core/|tests/support/)' }).Count -eq 0
        if ($onlyCore -and [string]::IsNullOrWhiteSpace($Labels)) {
            Write-Host "==> Affected: headless core only -> scoping CTest to t1_core" -ForegroundColor Cyan
            $Labels = 't1_core'
        }
    }
}

Enter-GnMsvcEnvironment

Push-Location $repoRoot
try {
    Write-Host "==> Configure ($Preset)" -ForegroundColor Cyan
    & cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "==> Build ($Preset)" -ForegroundColor Cyan
    $buildArgs = @('--build', '--preset', $Preset)
    $flatTargets = @($Targets | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    if ($flatTargets.Count -gt 0) {
        $buildArgs += '--target'
        $buildArgs += $flatTargets
    }
    & cmake @buildArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if (-not $SkipTests) {
        Write-Host "==> CTest ($Preset)" -ForegroundColor Cyan
        $testPreset = if ($Preset -eq 'asan') { 'asan-t1' } else { $Preset }
        $ctestArgs = @('--preset', $testPreset)
        if (-not [string]::IsNullOrWhiteSpace($Labels)) {
            $ctestArgs += @('-L', $Labels)
        }
        if (-not [string]::IsNullOrWhiteSpace($TestRegex)) {
            $ctestArgs += @('-R', $TestRegex)
        }
        & ctest @ctestArgs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} finally {
    Pop-Location
}
