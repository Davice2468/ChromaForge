# Sora Plugins for After Effects

Sora Plugins is a free Windows plug-in suite for Adobe After Effects. It includes **ChromaForge 1.2**, a color grading and optical effects plug-in with a single editor for combining effects, adjusting parameters, and previewing your look.

## Download

[Download Sora Plugins for Windows](https://github.com/Davice2468/ChromaForge/releases/latest/download/Sora-Plugins-AE-Windows.zip) or browse the [release notes](https://github.com/Davice2468/ChromaForge/releases/latest). The ZIP includes the suite installer, ChromaForge, and seven LUT presets.

## Installation

1. Close After Effects and extract the complete ZIP.
2. Run **SoraPlugins.exe** and accept the installation. Windows asks for administrator permission to copy the plug-in into Adobe's Common Plug-ins folder.
3. Start After Effects and choose **Effect → Sora Plugins → ChromaForge**. Open its editor from Effect Controls.

The installer places ChromaForge in `MediaCore/Sora Plugins/ChromaForge`. It backs up the old standalone copy in MediaCore and keeps its LUT paths available for existing projects.

Sora Plugins is the suite companion. It starts with Windows and checks for ChromaForge updates when After Effects starts. If an update is available, a dialog lets you install it or wait; the reminder returns on the next After Effects launch. Updates are installed after all After Effects instances close. A manual check is available from the Sora Plugins Start menu shortcut. Existing LUT presets are preserved.

The plugin has been tested with After Effects 2023 on Windows. Other versions may work, but compatibility is not guaranteed. The preset folder is next to the plugin, not in the After Effects animation preset folder.

## Features

- Visual editor with a live frame preview and a reorderable effect chain.
- Color grading, contrast, film, and lighting tools in one effect.
- Adjustable effect parameters, masks, blending and per-effect strength.
- 1D and 3D `.cube` LUT support, a 16-control LUT editor, and seven included LUT presets.
- 8-, 16-, and 32-bit processing, HDR values and alpha support.
- Effect chains saved with the After Effects project.

## Effects

**Color:** Exposure, Lift Gamma Gain, 3-Way Color, Color Filter, Temperature & Tint, Curves, Ranged Saturation, Cinematic Balance, Color Remap.

**Contrast:** Pop, Clarity, Deflare, Soft Clip, Dodge & Burn.

**Light:** Bloom, Anamorphic Streaks, Diffusion, Halation, Star Filter / Glitter, Light Rays, LightFlex.

**Film:** 3-Strip Process, Film Grain, Gradient, Cube LUT.

## Build from source

Windows x64, Git Bash, Python 3, LLVM-MinGW and the Adobe After Effects SDK are required. The Adobe SDK is not included in this repository. By default the scripts look in `_tools/`; set `AE_SDK` to the SDK `Examples` directory and `LLVM_MINGW` to the toolchain directory to use other locations.

```bash
bash tools/build_aex.sh
bash tools/build_sora.sh
powershell -NoProfile -File tools/package_suite.ps1
bash tools/build_plugin_test.sh
./build/cf_plugin_test.exe
```

The suite ZIP and the standalone AEX update asset are written to `dist/`.

## Notes

External LUT files are referenced by path rather than embedded in projects. If you move a project to another machine, make the LUT files available again. ChromaForge is independently developed and is not affiliated with Maxon or Adobe.

## Development

ChromaForge was built with support from OpenAI Codex.

The update companion retrieves the latest release metadata from GitHub over HTTPS and verifies the downloaded AEX against GitHub's SHA-256 asset digest. Releases must include an asset named `ChromaForge.aex` for update checks. The installer does not close After Effects or replace existing custom LUT presets.
