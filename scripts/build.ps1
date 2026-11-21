# One-shot Windows build via CMake presets (B-005). Run from "x64 Native Tools
# Command Prompt for VS 2022" or with pwsh. See DEPLOY.md.
param([string]$Preset = "windows-x64")
$ErrorActionPreference = "Stop"
Set-Location "$PSScriptRoot/.."

cmake --preset $Preset
cmake --build --preset $Preset
cmake --install "build/$Preset"
Write-Host "OK: deploy/$Preset"