#Requires -Version 5.1
# SPDX-License-Identifier: MIT
# NOTE: Keep this script ASCII-only (Windows PowerShell 5.1 ANSI parsing).
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$failures = 0

function Check([bool]$Condition, [string]$Message) {
    if ($Condition) {
        Write-Output "ok: $Message"
    } else {
        Write-Output "FAIL: $Message"
        $script:failures++
    }
}

$requiredFiles = @(
    'README.md',
    'README.en.md',
    'README.ja.md',
    'gakuloader-plugin.json',
    'assets\gakumarket-icon-light.svg',
    'assets\gakumarket-icon-dark.svg',
    'assets\gakumarket-wordmark-light.svg',
    'assets\gakumarket-wordmark-dark.svg',
    'docs\README.md',
    'docs\USER_GUIDE.md',
    'docs\PLUGIN_COMPATIBILITY.md',
    'docs\SECURITY_AND_ARCHITECTURE.md',
    'docs\DEVELOPMENT_AND_RPC.md'
)
foreach ($rel in $requiredFiles) {
    Check (Test-Path -LiteralPath (Join-Path $repo $rel) -PathType Leaf) "required file exists: $rel"
}

# Validate gakuloader-plugin.json and its referenced files
$manifestPath = Join-Path $repo 'gakuloader-plugin.json'
try {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    Check ($manifest.schema -eq 'gakuloader-plugin/1') 'gakuloader-plugin.json schema is gakuloader-plugin/1'
    Check ($manifest.id -eq 'gaku.market') 'gakuloader-plugin.json id is gaku.market'
    if ($manifest.localizedReadmes) {
        foreach ($prop in $manifest.localizedReadmes.PSObject.Properties) {
            $target = $prop.Value
            Check (Test-Path -LiteralPath (Join-Path $repo $target) -PathType Leaf) "localizedReadmes[$($prop.Name)] exists: $target"
        }
    } else {
        Check $false 'gakuloader-plugin.json defines localizedReadmes'
    }
    foreach ($iconField in @('icon', 'iconDark')) {
        $val = $manifest.$iconField
        Check (-not [string]::IsNullOrWhiteSpace($val)) "gakuloader-plugin.json defines $iconField"
        if (-not [string]::IsNullOrWhiteSpace($val)) {
            Check (Test-Path -LiteralPath (Join-Path $repo $val) -PathType Leaf) "$iconField exists: $val"
        }
    }
} catch {
    Check $false "gakuloader-plugin.json valid JSON: $($_.Exception.Message)"
}

# Validate JSON fenced blocks in onboarding/compatibility docs
foreach ($docRel in @('README.md', 'README.en.md', 'README.ja.md', 'docs\PLUGIN_COMPATIBILITY.md')) {
    $docPath = Join-Path $repo $docRel
    $raw = Get-Content -LiteralPath $docPath -Raw -Encoding UTF8
    $jsonBlocks = [regex]::Matches($raw, '(?ms)^```json\r?\n(.*?)\r?\n```')
    $idx = 0
    foreach ($blk in $jsonBlocks) {
        $idx++
        try {
            $null = $blk.Groups[1].Value | ConvertFrom-Json
            Check $true "$docRel json block #$idx parses cleanly"
        } catch {
            Check $false "$docRel json block #$idx parses cleanly: $($_.Exception.Message)"
        }
    }
}

# Validate local Markdown links and HTML img/source references (excluding code blocks)
$mdDocs = @(Get-ChildItem -LiteralPath $repo -Filter '*.md' -File) +
    @(Get-ChildItem -LiteralPath (Join-Path $repo 'docs') -Filter '*.md' -File -Recurse)
foreach ($doc in $mdDocs) {
    $text = Get-Content -LiteralPath $doc.FullName -Raw -Encoding UTF8
    $stripped = [regex]::Replace($text, '(?ms)^```[^\r\n]*\r?\n.*?^```[^\r\n]*', '')
    foreach ($link in [regex]::Matches($stripped, '\[[^\]]*\]\(([^\s)]+)\)')) {
        $target = $link.Groups[1].Value
        if ($target -match '^(?:[a-zA-Z][a-zA-Z0-9+.-]*:|#)') { continue }
        $target = [Uri]::UnescapeDataString(($target -split '#', 2)[0])
        if ([string]::IsNullOrWhiteSpace($target)) { continue }
        Check (Test-Path -LiteralPath (Join-Path $doc.DirectoryName $target)) "$($doc.Name) link target exists: $target"
    }
    foreach ($attr in [regex]::Matches($stripped, '(?:src|srcset|href)="([^"]+)"')) {
        $target = $attr.Groups[1].Value
        if ($target -match '^(?:[a-zA-Z][a-zA-Z0-9+.-]*:|#)') { continue }
        $target = [Uri]::UnescapeDataString(($target -split '#', 2)[0])
        if ([string]::IsNullOrWhiteSpace($target)) { continue }
        Check (Test-Path -LiteralPath (Join-Path $doc.DirectoryName $target)) "$($doc.Name) HTML asset target exists: $target"
    }
    foreach ($heading in [regex]::Matches($stripped, '(?m)^#{1,6}\s+(.+)$')) {
        $title = $heading.Groups[1].Value.Trim()
        $hasPairedJoin = $title -match '(\u4E0E|\u548C|\s&\s|\band\b|\u3068)'
        Check (-not $hasPairedJoin) "$($doc.Name) heading avoids paired join: $title"
    }
}

if ($failures -gt 0) {
    throw "GakuMarket documentation check failed: $failures failure(s)"
}
Write-Output 'PASS: all GakuMarket documentation, manifest, JSON example, heading, and link checks passed.'
