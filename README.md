# Sora Plugins — ChromaForge 1.2 for After Effects

A free Adobe After Effects plugin for building color grades and optical looks. ChromaForge offers a single editor for combining effects, adjusting their parameters, and previewing your look. It is an independent, free alternative to Magic Bullet Looks.

## Download

[Download the latest Windows plugin and seven LUT presets](https://github.com/Davice2468/ChromaForge/releases/latest/download/ChromaForge-AE-Windows.zip), or browse the [release notes](https://github.com/Davice2468/ChromaForge/releases/latest). The ZIP contains `ChromaForge.aex` and the `ChromaForge/Presets` folder.

## Installation

1. Close After Effects and extract the complete ZIP.
2. Run **SoraPlugins.exe** and accept the installation. Windows asks for administrator permission to copy the plug-in into Adobe's Common Plug-ins folder.
3. Start After Effects and apply **ChromaForge** to a layer or adjustment layer. Open its editor from Effect Controls.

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
bash tools/build_plugin_test.sh
./build/cf_plugin_test.exe
```

The plugin is written to `dist/ChromaForge.aex`. The source is available in this repository and through GitHub's automatically generated source archives.

## Notes

External LUT files are referenced by path rather than embedded in projects. If you move a project to another machine, make the LUT files available again. ChromaForge is independently developed and is not affiliated with Maxon or Adobe.

## Development

ChromaForge was built with support from OpenAI Codex.

The update companion retrieves the latest release metadata from GitHub over HTTPS and verifies the downloaded AEX against GitHub's SHA-256 asset digest. Releases must include an asset named `ChromaForge.aex` for update checks. The installer does not close After Effects or replace existing custom LUT presets.
