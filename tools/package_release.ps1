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
$setupBuildPath = Join-Path $repoRoot '_build\dev\GlassNoteSetup.exe'
if (-not $SkipBuild -or -not (Test-Path -LiteralPath $exePath) -or -not (Test-Path -LiteralPath $setupBuildPath)) {
    Write-Host "==> Building Release GlassNote.exe + GlassNoteSetup.exe (v$version)" -ForegroundColor Cyan
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'dev.ps1') -Preset dev -Targets GlassNote,GlassNoteSetup -SkipTests
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if (-not (Test-Path -LiteralPath $exePath)) {
    throw "Expected Release executable not found: $exePath"
}
if (-not (Test-Path -LiteralPath $setupBuildPath)) {
    throw "Expected Release installer not found: $setupBuildPath"
}

Write-Host "==> Verifying PE resources (multi-size icon, VS_VERSION_INFO, PerMonitorV2, payload)" -ForegroundColor Cyan
& python (Join-Path $PSScriptRoot 'verify_pe.py') $exePath --version $version
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& python (Join-Path $PSScriptRoot 'verify_pe.py') $setupBuildPath --version $version --expect-payload
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "==> Verifying silent sandbox install + SHA-256 parity + uninstall" -ForegroundColor Cyan
$sandboxDir = Join-Path ([System.IO.Path]::GetTempPath()) ("gn_setup_verify_" + [System.Guid]::NewGuid().ToString('N').Substring(0, 8))
try {
    $proc = Start-Process -FilePath $setupBuildPath -ArgumentList @('--silent', "--install-dir=$sandboxDir", '--no-shortcuts', '--no-registry', '--no-launch') -PassThru -Wait
    if ($proc.ExitCode -ne 0) { throw "Silent install failed with exit code $($proc.ExitCode)" }
    $installedExe = Join-Path $sandboxDir 'GlassNote.exe'
    if (-not (Test-Path -LiteralPath $installedExe)) { throw "Silent install did not extract GlassNote.exe" }
    $hSrc = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash.ToLowerInvariant()
    $hDst = (Get-FileHash -LiteralPath $installedExe -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hSrc -ne $hDst) { throw "Installed GlassNote.exe SHA256 mismatch ($hDst != $hSrc)" }

    $installedUninst = Join-Path $sandboxDir 'Uninstall.exe'
    if (-not (Test-Path -LiteralPath $installedUninst)) { throw "Silent install did not install Uninstall.exe" }
    $uProc = Start-Process -FilePath $installedUninst -ArgumentList @('--silent', '--uninstall', '--no-registry') -PassThru -Wait
    if ($uProc.ExitCode -ne 0) { throw "Silent uninstall failed with exit code $($uProc.ExitCode)" }
    Start-Sleep -Milliseconds 600
    if (Test-Path -LiteralPath $installedExe) { throw "Silent uninstall left GlassNote.exe behind" }
    if (Test-Path -LiteralPath $installedUninst) { throw "Silent uninstall left Uninstall.exe behind" }
    Write-Host "setup_verify OK: install -> SHA256 match -> Uninstall.exe self-cleanup clean" -ForegroundColor Green
} finally {
    if (Test-Path -LiteralPath $sandboxDir) {
        Remove-Item -LiteralPath $sandboxDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$releaseName = "v${version}_${stamp}"
$releasesRoot = Join-Path $repoRoot 'Final_Releases'
$releaseDir = Join-Path $releasesRoot $releaseName
New-Item -ItemType Directory -Path $releaseDir -Force | Out-Null

$dstExe = Join-Path $releaseDir 'GlassNote.exe'
$setupFileName = "GlassNote-Setup-v${version}.exe"
$dstSetup = Join-Path $releaseDir $setupFileName
Copy-Item -LiteralPath $exePath -Destination $dstExe -Force
Copy-Item -LiteralPath $setupBuildPath -Destination $dstSetup -Force
Copy-Item -LiteralPath $versionFile -Destination (Join-Path $releaseDir 'VERSION.txt') -Force

$hashExe = (Get-FileHash -LiteralPath $dstExe -Algorithm SHA256).Hash.ToLowerInvariant()
$hashSetup = (Get-FileHash -LiteralPath $dstSetup -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath (Join-Path $releaseDir 'SHA256.txt') -Encoding utf8NoBOM -Value @(
    ("{0}  GlassNote.exe" -f $hashExe)
    ("{0}  {1}" -f $hashSetup, $setupFileName)
)

$gitCommit = 'unknown'
if (Test-Path -LiteralPath (Join-Path $repoRoot '.git')) {
    $rev = (& git -C $repoRoot rev-parse --short HEAD 2>$null)
    if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($rev)) {
        $gitCommit = $rev.Trim()
    }
}

$exeBytes = (Get-Item -LiteralPath $dstExe).Length
$exeKiB = [Math]::Round($exeBytes / 1024.0, 1)
$setupBytes = (Get-Item -LiteralPath $dstSetup).Length
$setupKiB = [Math]::Round($setupBytes / 1024.0, 1)
$buildInfo = @(
    "Version: v$version"
    "Build: $stamp"
    "Commit: $gitCommit"
    "Platform: Windows 11 x64 (MSVC 2022 v143 / C++20 / DComp + Direct2D)"
    "Portable Executable: GlassNote.exe ($exeBytes bytes / $exeKiB KiB, zero external runtime DLLs)"
    "Windows Installer: $setupFileName ($setupBytes bytes / $setupKiB KiB, per-user GUI + Uninstall)"
    "SHA256 (Portable): $hashExe"
    "SHA256 (Installer): $hashSetup"
)
Set-Content -LiteralPath (Join-Path $releaseDir 'BUILD_INFO.txt') -Encoding utf8NoBOM -Value ($buildInfo -join "`r`n")
Set-Content -LiteralPath (Join-Path $releasesRoot 'LATEST.txt') -Encoding utf8NoBOM -Value $releaseName

if (-not $KeepBuild) {
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'clean.ps1')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host ("package_release OK: Final_Releases/{0}/ (GlassNote.exe={1} KiB, {2}={3} KiB)" -f $releaseName, $exeKiB, $setupFileName, $setupKiB) -ForegroundColor Green
