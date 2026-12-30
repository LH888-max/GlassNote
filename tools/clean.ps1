#Requires -Version 7.0
param(
    [switch]$WhatIf
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

$dirTargets = @(
    '_build',
    'build',
    '_install',
    'out',
    'tools/__pycache__'
)

$removed = [System.Collections.Generic.List[string]]::new()

foreach ($rel in $dirTargets) {
    $full = Join-Path $repoRoot $rel
    if (Test-Path -LiteralPath $full) {
        if (-not $WhatIf) {
            Remove-Item -LiteralPath $full -Recurse -Force
        }
        $removed.Add($rel)
    }
}

$strayFiles = Get-ChildItem -LiteralPath $repoRoot -Recurse -File -Force -ErrorAction SilentlyContinue |
    Where-Object {
        $_.FullName -notmatch '([\\/]\.git[\\/]|[\\/]src[\\/]third_party[\\/])' -and
        $_.Extension -in @('.tmp', '.log', '.dmp', '.pyc')
    }

foreach ($f in $strayFiles) {
    $rel = [System.IO.Path]::GetRelativePath($repoRoot, $f.FullName).Replace('\', '/')
    if (-not $WhatIf) {
        Remove-Item -LiteralPath $f.FullName -Force
    }
    $removed.Add($rel)
}

if ($removed.Count -eq 0) {
    Write-Host 'clean OK: workspace already clean (0 intermediate artifacts).' -ForegroundColor Green
} else {
    $verb = if ($WhatIf) { 'Would remove' } else { 'Removed' }
    Write-Host ("clean OK: {0} {1} item(s): {2}" -f $verb, $removed.Count, ($removed -join ', ')) -ForegroundColor Green
}
