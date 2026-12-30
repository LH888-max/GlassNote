#Requires -Version 7.0
param(
    [switch]$SkipBuild,
    [switch]$KeepBuild
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

$versionFile = Join-Path $repoRoot 'VERSION.txt'
$version = (Get-Content -LiteralPath $versionFile -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') {
    throw "Invalid VERSION.txt value: '$version'"
}

$exePath = Join-Path $repoRoot '_build\dev\GlassNote.exe'
if (-not $SkipBuild -or -not (Test-Path -LiteralPath $exePath)) {
    Write-Host "==> Building Release GlassNote.exe (v$version)" -ForegroundColor Cyan
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'dev.ps1') -Preset dev -Targets GlassNote -SkipTests
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if (-not (Test-Path -LiteralPath $exePath)) {
    throw "Expected Release executable not found: $exePath"
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$releaseName = "v${version}_${stamp}"
$releasesRoot = Join-Path $repoRoot 'Final_Releases'
$releaseDir = Join-Path $releasesRoot $releaseName
New-Item -ItemType Directory -Path $releaseDir -Force | Out-Null

$dstExe = Join-Path $releaseDir 'GlassNote.exe'
Copy-Item -LiteralPath $exePath -Destination $dstExe -Force
Copy-Item -LiteralPath $versionFile -Destination (Join-Path $releaseDir 'VERSION.txt') -Force

$hash = (Get-FileHash -LiteralPath $dstExe -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath (Join-Path $releaseDir 'SHA256.txt') -Encoding utf8NoBOM -Value ("{0}  GlassNote.exe" -f $hash)

$gitCommit = 'unknown'
if (Test-Path -LiteralPath (Join-Path $repoRoot '.git')) {
    $rev = (& git -C $repoRoot rev-parse --short HEAD 2>$null)
    if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($rev)) {
        $gitCommit = $rev.Trim()
    }
}

$sizeBytes = (Get-Item -LiteralPath $dstExe).Length
$sizeKiB = [Math]::Round($sizeBytes / 1024.0, 1)
$buildInfo = @(
    "Version: v$version"
    "Build: $stamp"
    "Commit: $gitCommit"
    "Platform: Windows 11 x64 (MSVC 2022 v143 / C++20 / DComp + Direct2D)"
    "Executable: GlassNote.exe"
    "Size: $sizeBytes bytes ($sizeKiB KiB, zero external runtime DLLs)"
    "SHA256: $hash"
)
Set-Content -LiteralPath (Join-Path $releaseDir 'BUILD_INFO.txt') -Encoding utf8NoBOM -Value ($buildInfo -join "`r`n")
Set-Content -LiteralPath (Join-Path $releasesRoot 'LATEST.txt') -Encoding utf8NoBOM -Value $releaseName

if (-not $KeepBuild) {
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'clean.ps1')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host ("package_release OK: Final_Releases/{0}/GlassNote.exe ({1} KiB, sha256={2}...)" -f $releaseName, $sizeKiB, $hash.Substring(0, 12)) -ForegroundColor Green
