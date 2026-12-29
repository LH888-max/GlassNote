#Requires -Version 7.0
<#
.SYNOPSIS
    Fast (<1s) Git pre-commit guard: checks VERSION.txt, doc byte budgets, stray .md files,
    and hotpath/architecture static rules before every commit.
#>

$ErrorActionPreference = 'Stop'
& pwsh -NoProfile -File (Join-Path $PSScriptRoot 'lint_diff.ps1')
exit $LASTEXITCODE
