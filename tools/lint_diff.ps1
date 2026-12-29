#Requires -Version 7.0
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

$versionPath = Join-Path $repoRoot 'VERSION.txt'
if (-not (Test-Path -LiteralPath $versionPath -PathType Leaf)) {
    throw "Missing VERSION.txt at $versionPath"
}
$versionText = (Get-Content -LiteralPath $versionPath -Raw -Encoding utf8).Trim()
if ($versionText -notmatch '^\d+\.\d+\.\d+$') {
    throw "Invalid VERSION.txt content: '$versionText'"
}

$python = (Get-Command python -ErrorAction Stop).Source
& $python (Join-Path $PSScriptRoot 'audit_perf_hotpaths.py') --self-test
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $python (Join-Path $PSScriptRoot 'audit_perf_hotpaths.py')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "lint_diff OK: version=$versionText, 0 violations" -ForegroundColor Green
