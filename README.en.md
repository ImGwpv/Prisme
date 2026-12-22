<div align="center">

# Prisme

**A real-time audio visualizer for FL Studio that draws what is actually in the sound.**

[![Version](https://img.shields.io/github/v/release/ImGwpv/Prisme?label=version&color=ff9a00)](https://github.com/ImGwpv/Prisme/releases/latest)
![Format](https://img.shields.io/badge/format-VST3-2b2f36)
![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20%C2%B7%2064--bit-2b2f36)
[![Licence](https://img.shields.io/badge/licence-AGPL--3.0-2b2f36)](LICENSE)

[**Download**](https://github.com/ImGwpv/Prisme/releases/latest) · [Install](#installation) · [Modes](#eight-modes) · [Build](#building) · [Français](README.md)

<img src="docs/prisme.gif" width="800" alt="Prisme moving from Beam to Strata, Fluid, Terrain and Halo on the same track">

</div>

No shape is pre-animated: everything drawn comes from a measurement of the signal. In silence, the picture comes to rest. The audio itself passes through untouched.

## Eight modes

| | |
|:---:|:---:|
| <img src="docs/modes/beam.png" alt="Beam mode"><br>**Beam** · 3D stereo oscilloscope: the camera circles it and picks new angles at random | <img src="docs/modes/spectrum.png" alt="Spectrum mode"><br>**Spectrum** · Calibrated spectrum with peaks, stereo and harmonics of the detected note |
| <img src="docs/modes/strata.png" alt="Strata mode"><br>**Strata** · The real waveform of each of six bands | <img src="docs/modes/halo.png" alt="Halo mode"><br>**Halo** · Circular left / right spectrum with the beam at its core |
| <img src="docs/modes/cymatics.png" alt="Cymatics mode"><br>**Cymatics** · Sand on a plate vibrating at the frequencies being played | <img src="docs/modes/fluid.png" alt="Fluid mode"><br>**Fluid** · A simulated fluid pushed by each band |
| <img src="docs/modes/terrain.png" alt="Terrain mode"><br>**Terrain** · The spectrum and its last seconds, in relief | <img src="docs/modes/line.png" alt="Line mode"><br>**Line** · One quiet line, with peak, RMS, crest and correlation |

## Installation

1. Download the zip of the [latest release](https://github.com/ImGwpv/Prisme/releases/latest) and close FL Studio.
2. Copy the whole `Prisme.vst3` folder to `C:\Program Files\Common Files\VST3`.
3. In FL Studio: **Options → Manage plugins → Find installed plugins**.
4. Add Prisme to a Mixer effect slot, on the Master for instance.

A graphics card with OpenGL 3.3 is required. There is nothing else to install.

> [!NOTE]
> Prisme passes [pluginval](https://github.com/Tracktion/pluginval) at its strictest level (10) and a set of checks in a purpose-built VST3 host. It has not been validated inside FL Studio itself yet: if something is off, [open an issue](https://github.com/ImGwpv/Prisme/issues).

## How it works

The **audio thread** copies samples and does nothing else: no lock, no allocation, no disk access.

The **analysis thread** runs about 190 times per second: three FFT lengths (frequency detail in the lows, time detail in the highs), six Linkwitz-Riley bands, adaptive onset detection per band, spectral flux, RMS, peak, stereo correlation, pitch and its harmonics.

The **render thread** (OpenGL, HDR) interpolates between real measurements and follows the screen, even when the host delivers audio in large blocks.

| Measured on a Ryzen 5 5600G and an RX 6750 XT | |
|---|---|
| Level error, 31 Hz to 15 kHz | under 1.2 dB |
| Frame rate on a 165 Hz screen | 165 fps |
| Load at 165 fps | 25 to 30 % of one core, or 2 to 3 % of the CPU |
| Latency added to the audio | none |

## Building

You need Windows, Git, and Visual Studio 2022 (or its Build Tools) with "Desktop development with C++". JUCE is downloaded on the first run.

```powershell
git clone https://github.com/ImGwpv/Prisme.git
cd Prisme
.\build.ps1        # builds the VST3
.\package.ps1      # optimised build, zipped into dist\
```

## Licence

[AGPL-3.0](LICENSE). Prisme uses [JUCE 9](https://juce.com) under the same licence. VST is a trademark of Steinberg Media Technologies GmbH. FL Studio is a trademark of Image-Line; this project is not affiliated with it.
