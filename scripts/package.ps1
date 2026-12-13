# One-shot Windows deploy package (B-061, REQ-DEPLOY-01). Mirrors
# scripts/package.sh: build + install via the preset, then zip
# deploy/<preset>/ to deploy\mo_maldds-<ver>-<preset>.zip.
# Run from "x64 Native Tools Command Prompt for VS 2022" or with pwsh.
# Usage: .\scripts\package.ps1 [-Preset windows-x64]   See DEPLOY.md.
param([string]$Preset = "windows-x64")
$ErrorActionPreference = "Stop"
Set-Location "$PSScriptRoot/.."

# 0. Clean prefix — `cmake --install` never removes pre-existing files; a
#    deploy tree with accumulated history would leak stale contents into the
#    zip (measured on Linux 2026-12-13: a pre-B-061 era install left `bar`
#    + the MAL libs in deploy/linux-x64/). See scripts/package.sh step 0.
$dest = "deploy/$Preset"
if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }

# 1. configure + build + install — build.ps1 is the single source of truth.
& "$PSScriptRoot/build.ps1" $Preset

# 2. Version from the installed config (single source of truth: project()).
$versionFile = "$dest/lib/cmake/moMalDDS/moMalDDSConfigVersion.cmake"
if (-not (Test-Path $versionFile)) {
    throw "RED: $versionFile missing — install surface incomplete?"
}
$match = Select-String -Path $versionFile -Pattern 'set\(PACKAGE_VERSION "([^"]+)"\)'
if (-not $match) {
    throw "RED: could not read PACKAGE_VERSION from $versionFile"
}
$ver = $match.Matches[0].Groups[1].Value

# 3. Package-root extras (skipped silently until they land — B-063 etc.).
foreach ($extra in @("THIRD_PARTY_NOTICES.md", "README_LINUX.txt", "README_WINDOWS.txt")) {
    if (Test-Path $extra) { Copy-Item $extra $dest -Force }
}

# 4. Zip: contents at the ZIP ROOT; `Expand-Archive -DestinationPath <empty
#    dir>` yields the package tree directly (DEPLOY.md).
$zip = "deploy/mo_maldds-$ver-$Preset.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$dest/*" -DestinationPath $zip

$sizeMB = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Host "OK: $zip ($sizeMB MB)"