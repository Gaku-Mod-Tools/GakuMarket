#Requires -Version 5.1
# NOTE: Keep this script ASCII-only (Windows PowerShell 5.1 ANSI parsing).
[CmdletBinding()]
param(
    [ValidateSet('Ci', 'Install', 'Skip')]
    [string]$Dependencies = 'Ci',
    [string]$StageDir = '',
    [string]$AllowedStageRoot = ''
)

$ErrorActionPreference = 'Stop'
$frontendRoot = $PSScriptRoot
$repoRoot = [System.IO.Path]::GetFullPath((Split-Path -Parent $frontendRoot))
$resolvedStageDir = if ([string]::IsNullOrWhiteSpace($StageDir)) {
    ''
} else {
    [System.IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($StageDir))
}
$resolvedStageRoot = if ([string]::IsNullOrWhiteSpace($AllowedStageRoot)) {
    Join-Path $repoRoot 'build'
} else {
    [System.IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($AllowedStageRoot))
}
$packageJson = Join-Path $frontendRoot 'package.json'
$packageLock = Join-Path $frontendRoot 'package-lock.json'
$viteConfig = Join-Path $frontendRoot 'vite.config.ts'
$distDir = Join-Path $frontendRoot 'dist'

foreach ($required in @($packageJson, $viteConfig)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Missing frontend input: $required"
    }
}
if ($Dependencies -eq 'Ci' -and -not (Test-Path -LiteralPath $packageLock -PathType Leaf)) {
    throw "Missing frontend lockfile for -Dependencies Ci: $packageLock"
}

$npmCommand = Get-Command npm.cmd -ErrorAction SilentlyContinue
if (-not $npmCommand) {
    throw 'npm.cmd was not found. Install Node.js/npm and make npm.cmd available on PATH.'
}

$viteText = Get-Content -LiteralPath $viteConfig -Raw
if ($viteText -notmatch "base\s*:\s*['""]\.\/['""]") {
    throw "vite.config.ts must keep base './' for offline GakuMarket.UI virtual-host assets."
}

function Assert-ProductionAssets {
    param([string]$Directory)

    $index = Join-Path $Directory 'index.html'
    if (-not (Test-Path -LiteralPath $index -PathType Leaf)) {
        throw "Production build is missing index.html: $index"
    }

    $entries = @(Get-ChildItem -LiteralPath $Directory -Recurse -File -Force)
    foreach ($entry in $entries) {
        if ($entry.Extension -ieq '.map' -or $entry.Extension -ieq '.tsbuildinfo') {
            throw "Production assets must not contain source maps or build info: $($entry.FullName)"
        }
        if ($entry.FullName -match '[\\/]node_modules[\\/]') {
            throw "Production assets must not contain node_modules: $($entry.FullName)"
        }
    }
    if (-not @($entries | Where-Object { $_.Extension -ieq '.js' }).Count) {
        throw 'Production build produced no JavaScript asset.'
    }
    if (-not @($entries | Where-Object { $_.Extension -ieq '.css' }).Count) {
        throw 'Production build produced no CSS asset.'
    }
}

Push-Location -LiteralPath $frontendRoot
try {
    $env:CI = '1'
    $env:NPM_CONFIG_UPDATE_NOTIFIER = 'false'
    $env:NPM_CONFIG_AUDIT = 'false'
    $env:NPM_CONFIG_FUND = 'false'

    if ($Dependencies -ne 'Skip') {
        $npmVerb = if ($Dependencies -eq 'Ci') { 'ci' } else { 'install' }
        Write-Host "Installing frontend dependencies with npm $npmVerb..." -ForegroundColor Cyan
        $global:LASTEXITCODE = 0
        & $npmCommand.Source $npmVerb '--ignore-scripts' '--no-audit' '--no-fund'
        if ($LASTEXITCODE -ne 0) {
            throw "npm $npmVerb failed with exit code $LASTEXITCODE"
        }
    }

    Write-Host 'Building production frontend (tsc -b && vite build)...' -ForegroundColor Cyan
    $global:LASTEXITCODE = 0
    & $npmCommand.Source run build
    if ($LASTEXITCODE -ne 0) {
        throw "npm run build failed with exit code $LASTEXITCODE"
    }

    Assert-ProductionAssets -Directory $distDir
    $assetCount = @(Get-ChildItem -LiteralPath $distDir -Recurse -File).Count
    Write-Host "Successfully built offline frontend: $distDir ($assetCount files)" -ForegroundColor Green

    if (-not [string]::IsNullOrWhiteSpace($resolvedStageDir)) {
        $stageFull = $resolvedStageDir
        $allowedRoot = $resolvedStageRoot.TrimEnd('\') + '\'
        if (-not $stageFull.StartsWith($allowedRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "StageDir must stay under $allowedRoot; got $stageFull"
        }
        if (Test-Path -LiteralPath $stageFull) {
            Remove-Item -LiteralPath $stageFull -Recurse -Force
        }
        New-Item -ItemType Directory -Path $stageFull -Force | Out-Null
        $distPrefix = [System.IO.Path]::GetFullPath($distDir).TrimEnd('\')
        foreach ($asset in @(Get-ChildItem -LiteralPath $distDir -Recurse -File -Force)) {
            $relative = $asset.FullName.Substring($distPrefix.Length + 1)
            $dest = Join-Path $stageFull $relative
            $destParent = Split-Path -Parent $dest
            if (-not (Test-Path -LiteralPath $destParent -PathType Container)) {
                New-Item -ItemType Directory -Path $destParent -Force | Out-Null
            }
            Copy-Item -LiteralPath $asset.FullName -Destination $dest -Force
        }
        Assert-ProductionAssets -Directory $stageFull
        Write-Host "Staged GakuMarket.UI assets to: $stageFull ($assetCount files)" -ForegroundColor Green
    }
}
finally {
    Pop-Location
}
