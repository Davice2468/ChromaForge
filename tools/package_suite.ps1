$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$dist = Join-Path $root 'dist'
$package = Join-Path $dist 'suite'
$component = Join-Path $package 'Sora Plugins/ChromaForge'
$presets = Join-Path $component 'Presets'

foreach ($file in 'ChromaForge.aex', 'SoraPlugins.exe') {
    if (-not (Test-Path -LiteralPath (Join-Path $dist $file) -PathType Leaf)) {
        throw "Build $file before packaging the suite."
    }
}

New-Item -ItemType Directory -Force -Path $presets | Out-Null
Copy-Item -LiteralPath (Join-Path $dist 'SoraPlugins.exe') -Destination $package -Force
Copy-Item -LiteralPath (Join-Path $dist 'ChromaForge.aex') -Destination $component -Force
$luts = Get-ChildItem -LiteralPath (Join-Path $root 'assets/luts') -File -Filter '*.cube'
foreach ($lut in $luts) {
    Copy-Item -LiteralPath $lut.FullName -Destination $presets -Force
}
Compress-Archive -LiteralPath (Join-Path $package 'SoraPlugins.exe'), (Join-Path $package 'Sora Plugins') `
    -DestinationPath (Join-Path $dist 'Sora-Plugins-AE-Windows.zip') -Force
