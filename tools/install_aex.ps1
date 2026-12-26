# ChromaForge - installs dist\ChromaForge.aex into an After Effects plug-ins folder.
# Run from an elevated PowerShell prompt (the target lives under Program Files):
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\install_aex.ps1
#
# -PluginRoot is the folder that receives ChromaForge.aex.
#   After Effects only : C:\Program Files\Adobe\Adobe After Effects 2023\Support Files\Plug-ins\ChromaForge
#   Shared CC folder   : C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore
param(
    [string]$AexPath = (Join-Path $PSScriptRoot '..\dist\ChromaForge.aex'),
    [string]$PluginRoot = 'C:\Program Files\Adobe\Adobe After Effects 2023\Support Files\Plug-ins\ChromaForge'
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path $AexPath)) {
    throw "ChromaForge.aex not found at $AexPath. Run tools\build_aex.sh first."
}
if (-not (Test-Path $PluginRoot)) {
    throw "Plug-ins folder not found: $PluginRoot"
}

$target = Join-Path $PluginRoot 'ChromaForge.aex'
try {
    Copy-Item -Force $AexPath $target
} catch {
    throw "Could not write $target (is After Effects still running?). $($_.Exception.Message)"
}

$source = (Get-FileHash $AexPath -Algorithm SHA256).Hash
$installed = (Get-FileHash $target -Algorithm SHA256).Hash
Write-Host "Installed: $target"
Write-Host "SHA-256  : $installed"
if ($source -ne $installed) { throw "Copy verification failed." }
Write-Host "Restart After Effects, then use Effect > ChromaForge > ChromaForge."
