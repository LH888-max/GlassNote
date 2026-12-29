#Requires -Version 7.0
<#
.SYNOPSIS
    Zero-hardcoding toolchain resolver for GlassNote (MSVC 2022 v143, Win11 SDK, CMake, Ninja, Python).
    Resolution order: explicit parameter -> env vars -> tools/.toolchain.local.json -> dynamic discovery.
#>

$script:LocalConfigPath = Join-Path $PSScriptRoot '.toolchain.local.json'

function Get-GnLocalConfig {
    if (Test-Path -LiteralPath $script:LocalConfigPath -PathType Leaf) {
        try {
            return (Get-Content -LiteralPath $script:LocalConfigPath -Raw -Encoding utf8 | ConvertFrom-Json)
        } catch {
            Write-Warning "Failed to parse $($script:LocalConfigPath): $($_.Exception.Message)"
        }
    }
    return $null
}

function Resolve-GnVsInstallPath {
    param([string]$Requested = '')
    if (-not [string]::IsNullOrWhiteSpace($Requested) -and (Test-Path -LiteralPath $Requested)) {
        return $Requested
    }
    if (-not [string]::IsNullOrWhiteSpace($env:GN_VS_PATH) -and (Test-Path -LiteralPath $env:GN_VS_PATH)) {
        return $env:GN_VS_PATH
    }
    $cfg = Get-GnLocalConfig
    if ($cfg -and $cfg.PSObject.Properties['vsPath'] -and (Test-Path -LiteralPath $cfg.vsPath)) {
        return $cfg.vsPath
    }
    $pf86 = ${env:ProgramFiles(x86)}
    if ($pf86) {
        $vswhere = Join-Path $pf86 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
            $found = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1)
            if (-not [string]::IsNullOrWhiteSpace($found) -and (Test-Path -LiteralPath $found)) {
                return $found.Trim()
            }
        }
    }
    throw "Visual Studio 2022 with C++ x64 build tools not found. Set GN_VS_PATH or tools/.toolchain.local.json."
}

function Resolve-GnToolExe {
    param(
        [Parameter(Mandatory)][string]$Name,
        [string]$ConfigKey = '',
        [string[]]$ExtraDirs = @()
    )
    $cfg = Get-GnLocalConfig
    if ($ConfigKey -and $cfg -and $cfg.PSObject.Properties[$ConfigKey] -and (Test-Path -LiteralPath $cfg.$ConfigKey -PathType Leaf)) {
        return $cfg.$ConfigKey
    }
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd -and -not [string]::IsNullOrWhiteSpace($cmd.Source)) {
        return $cmd.Source
    }
    foreach ($dir in $ExtraDirs) {
        if (-not [string]::IsNullOrWhiteSpace($dir)) {
            $cand = Join-Path $dir $Name
            if (Test-Path -LiteralPath $cand -PathType Leaf) {
                return $cand
            }
        }
    }
    throw "Required tool '$Name' not found in PATH."
}

function Enter-GnMsvcEnvironment {
    param([string]$VsPath = '')
    if (-not [string]::IsNullOrWhiteSpace($env:VCToolsInstallDir) -and (Get-Command 'cl.exe' -ErrorAction SilentlyContinue)) {
        $env:VSLANG = '1033'
        return
    }
    $resolvedVs = Resolve-GnVsInstallPath -Requested $VsPath
    $vcvars = Join-Path $resolvedVs 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path -LiteralPath $vcvars -PathType Leaf)) {
        throw "vcvars64.bat not found under '$resolvedVs'."
    }
    $dump = & cmd.exe /d /s /c "`"$vcvars`" >nul && set"
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to initialize MSVC x64 environment via vcvars64.bat (exit=$LASTEXITCODE)."
    }
    foreach ($line in $dump) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) {
            $key = $line.Substring(0, $eq)
            $val = $line.Substring($eq + 1)
            [System.Environment]::SetEnvironmentVariable($key, $val, 'Process')
        }
    }
    $env:VSLANG = '1033'

    # Ensure cmake & ninja are discoverable even if installed outside system PATH
    $cmakeDir = Split-Path (Resolve-GnToolExe -Name 'cmake.exe' -ConfigKey 'cmakeExe' -ExtraDirs @(
        (Join-Path $resolvedVs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin')
    )) -Parent
    $ninjaDir = Split-Path (Resolve-GnToolExe -Name 'ninja.exe' -ConfigKey 'ninjaExe' -ExtraDirs @(
        (Join-Path $resolvedVs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja')
    )) -Parent
    foreach ($d in @($cmakeDir, $ninjaDir)) {
        if ($env:PATH -notlike "*$d*") {
            $env:PATH = "$d;$env:PATH"
        }
    }
}

Export-ModuleMember -Function Resolve-GnVsInstallPath, Resolve-GnToolExe, Enter-GnMsvcEnvironment
