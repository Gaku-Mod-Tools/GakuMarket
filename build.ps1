#Requires -Version 5.1
# SPDX-License-Identifier: MIT
# NOTE: Keep this script ASCII-only (Windows PowerShell 5.1 ANSI parsing).
[CmdletBinding()]
param(
    [ValidateSet('Runtime', 'Frontend', 'Tests', 'All')]
    [string]$Target = 'All',
    [ValidateSet('Release', 'Debug', 'Both')]
    [string]$Configuration = 'Both',
    [string]$OutputRoot = '',
    [string]$WindowsSdkRoot = '',
    [string]$VisualStudioPath = '',
    [ValidateSet('Auto', 'Ci', 'Install', 'Skip')]
    [string]$FrontendDependencies = 'Auto'
)

$ErrorActionPreference = 'Stop'
$repo = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($OutputRoot)) {
    $OutputRoot = Join-Path $repo 'build'
}
$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null

$vs = $VisualStudioPath
if (($Target -in @('Runtime', 'Tests', 'All')) -and [string]::IsNullOrWhiteSpace($vs)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'vswhere.exe not found.' }
    $vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ([string]::IsNullOrWhiteSpace($vs)) { throw 'MSVC x64 toolset not found.' }
}

$configs = switch ($Configuration) {
    'Release' { @('Release') }
    'Debug' { @('Debug') }
    'Both' { @('Release', 'Debug') }
}

if ($Target -in @('Runtime', 'All')) {
    $pathValue = (($env:Path -split ';') | Where-Object { $_ } | Select-Object -Unique) -join ';'
    foreach ($key in @('PATH', 'Path', 'path')) { [Environment]::SetEnvironmentVariable($key, $null, 'Process') }
    $env:Path = $pathValue

    $msbuild = Join-Path $vs 'MSBuild\Current\Bin\MSBuild.exe'
    $toolset = if ([IO.File]::Exists((Join-Path $vs 'MSBuild\Microsoft\VC\v180\Platforms\x64\PlatformToolsets\v145\Toolset.props'))) { 'v145' } else { 'v143' }

    foreach ($cfg in $configs) {
        $nativeOut = if ($cfg -eq 'Release') { Join-Path $OutputRoot 'native' } else { Join-Path $OutputRoot 'native-debug' }
        $nativeObj = Join-Path $OutputRoot ("obj\native-$cfg")
        New-Item -ItemType Directory -Path $nativeOut, $nativeObj -Force | Out-Null

        & $msbuild (Join-Path $repo 'GakuMarket.vcxproj') "/p:Configuration=$cfg" '/p:Platform=x64' "/p:PlatformToolset=$toolset" `
            "/p:OutDir=$nativeOut/" "/p:IntDir=$nativeObj/" '/nologo' '/verbosity:minimal'
        if ($LASTEXITCODE -ne 0) { throw ("GakuMarket $cfg runtime build failed: " + $LASTEXITCODE) }
    }
}

if ($Target -in @('Frontend', 'All')) {
    $resolvedDeps = $FrontendDependencies
    if ($resolvedDeps -eq 'Auto') {
        $viteBin = Join-Path $repo 'frontend\node_modules\.bin\vite.cmd'
        $resolvedDeps = if (Test-Path -LiteralPath $viteBin -PathType Leaf) { 'Skip' } else { 'Install' }
    }
    $uiStageDir = Join-Path $OutputRoot 'native\GakuMarket.UI'
    $global:LASTEXITCODE = 0
    & (Join-Path $repo 'frontend\build.ps1') -Dependencies $resolvedDeps -StageDir $uiStageDir -AllowedStageRoot $OutputRoot
    if ($LASTEXITCODE -ne 0) { throw ('GakuMarket frontend build failed: ' + $LASTEXITCODE) }

    if ($Configuration -in @('Debug', 'Both')) {
        $debugUiDir = Join-Path $OutputRoot 'native-debug\GakuMarket.UI'
        if (Test-Path -LiteralPath $debugUiDir) { Remove-Item -LiteralPath $debugUiDir -Recurse -Force }
        Copy-Item -LiteralPath $uiStageDir -Destination $debugUiDir -Recurse -Force
    }
}

if ($Target -in @('Tests', 'All')) {
    & (Join-Path $repo 'tests\run_tests.ps1') -OutputRoot $OutputRoot -VisualStudioPath $vs -WindowsSdkRoot $WindowsSdkRoot
    if ($LASTEXITCODE -ne 0) { throw ('GakuMarket native tests failed: ' + $LASTEXITCODE) }

    Push-Location -LiteralPath (Join-Path $repo 'frontend')
    try {
        $global:LASTEXITCODE = 0
        & npm.cmd run test
        if ($LASTEXITCODE -ne 0) { throw ('GakuMarket frontend vitest failed: ' + $LASTEXITCODE) }
    }
    finally {
        Pop-Location
    }
}

Write-Host ('GakuMarket build target completed: ' + $Target) -ForegroundColor Green
