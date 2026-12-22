<div align="center">

# Prisme

**Un visualiseur audio en temps réel pour FL Studio, qui dessine ce que contient vraiment le son.**

[![Version](https://img.shields.io/github/v/release/ImGwpv/Prisme?label=version&color=ff9a00)](https://github.com/ImGwpv/Prisme/releases/latest)
![Format](https://img.shields.io/badge/format-VST3-2b2f36)
![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20%C2%B7%2064%20bits-2b2f36)
[![Licence](https://img.shields.io/badge/licence-AGPL--3.0-2b2f36)](LICENSE)

[**Télécharger**](https://github.com/ImGwpv/Prisme/releases/latest) · [Installer](#installation) · [Les modes](#les-huit-modes) · [Compiler](#compiler) · [English](README.en.md)

<img src="docs/prisme.gif" width="800" alt="Prisme passant des modes Beam à Strata, Fluid, Terrain puis Halo sur le même morceau">

</div>

Aucune forme n'est préprogrammée : tout ce qui est dessiné vient d'une mesure du signal. En silence, l'image s'immobilise. Le son, lui, traverse le plugin sans être modifié.

## Les huit modes

| | |
|:---:|:---:|
| <img src="docs/modes/beam.png" alt="Mode Beam"><br>**Beam** · Oscilloscope stéréo en 3D : la caméra tourne autour et change de vue au hasard | <img src="docs/modes/spectrum.png" alt="Mode Spectrum"><br>**Spectrum** · Spectre calibré, crêtes, stéréo et harmoniques de la note détectée |
| <img src="docs/modes/strata.png" alt="Mode Strata"><br>**Strata** · La vraie forme d'onde de chacune des six bandes | <img src="docs/modes/halo.png" alt="Mode Halo"><br>**Halo** · Spectre circulaire gauche / droite, avec le faisceau au centre |
| <img src="docs/modes/cymatics.png" alt="Mode Cymatics"><br>**Cymatics** · Du sable sur une plaque qui vibre aux fréquences jouées | <img src="docs/modes/fluid.png" alt="Mode Fluid"><br>**Fluid** · Un fluide simulé, poussé par chaque bande |
| <img src="docs/modes/terrain.png" alt="Mode Terrain"><br>**Terrain** · Le spectre et ses dernières secondes, en relief | <img src="docs/modes/line.png" alt="Mode Line"><br>**Line** · Une ligne discrète, avec Peak, RMS, Crest et corrélation |

## Installation

1. Télécharge le zip de la [dernière version](https://github.com/ImGwpv/Prisme/releases/latest) et ferme FL Studio.
2. Copie le dossier `Prisme.vst3` entier dans `C:\Program Files\Common Files\VST3`.
3. Dans FL Studio : **Options → Manage plugins → Find installed plugins**.
4. Ajoute Prisme sur un slot d'effet du Mixer, par exemple sur le Master.

Il faut une carte graphique compatible OpenGL 3.3. Rien d'autre à installer.

> [!NOTE]
> Prisme passe [pluginval](https://github.com/Tracktion/pluginval) au niveau maximal (10) et une série de tests dans un hôte VST3 maison. Il n'a pas encore été validé dans FL Studio même : si quelque chose cloche, [ouvre un ticket](https://github.com/ImGwpv/Prisme/issues).

## L'interface

<img src="docs/interface.png" alt="Mode Spectrum avec le panneau de réglages ouvert">

Les commandes apparaissent avec la souris et s'effacent avec elle. La fenêtre se redimensionne librement, et tout est enregistré avec le projet.

- **Image** : mouvement, halo, traînée, luminosité, opacité, plus un réglage propre à chaque mode et l'orbite de la caméra pour Beam
- **Signal** : sensibilité globale et par registre (grave, médium, aigu), pente, plage dynamique
- **Temps** : attaque, relâchement, lissage fréquentiel, pause sur image
- **Couleurs** : huit palettes et une neuvième à composer soi-même

## Comment ça marche

```mermaid
flowchart LR
    A[Thread audio] -->|copie sans verrou| B[Thread d'analyse]
    B -->|mesures horodatées| C[Thread de rendu]
    C --> D[Écran]
```

**Le thread audio** recopie les échantillons et rien d'autre : ni verrou, ni allocation, ni accès disque.

**L'analyse** tourne environ 190 fois par seconde :

- trois FFT de longueurs différentes, pour séparer les graves et suivre les aigus en même temps ;
- six bandes découpées par filtres Linkwitz-Riley, pour voir un kick sans attendre une fenêtre FFT ;
- attaques détectées par bande avec un seuil adaptatif, flux spectral, RMS, crête, corrélation stéréo ;
- hauteur de note par autocorrélation, puis niveau de ses harmoniques.

**Le rendu** (OpenGL, HDR) interpole entre les mesures réelles et avance au rythme de l'écran, même quand l'hôte livre le son par gros blocs.

| Mesuré sur un Ryzen 5 5600G et une RX 6750 XT | |
|---|---|
| Erreur de niveau, 31 Hz à 15 kHz | moins de 1,2 dB |
| Cadence sur un écran 165 Hz | 165 images/s |
| Charge à 165 images/s | 25 à 30 % d'un cœur, soit 2 à 3 % du processeur |
| Latence ajoutée au son | aucune |

## Compiler

Il faut Windows, Git et Visual Studio 2022 (ou ses Build Tools) avec « Développement Desktop en C++ ». JUCE est téléchargé au premier lancement.

```powershell
git clone https://github.com/ImGwpv/Prisme.git
cd Prisme
.\build.ps1        # compile le VST3
.\package.ps1      # version optimisée et zip dans dist\
```

| Dossier | Contenu |
|---|---|
| [`Source/dsp`](Source/dsp) | Le moteur d'analyse, indépendant de l'affichage |
| [`Source/gfx`](Source/gfx) | Le moteur de rendu, et un fichier par mode dans [`modes`](Source/gfx/modes) |
| [`Source/ui`](Source/ui) | L'interface |
| [`Tests`](Tests) | Tests du DSP sur des signaux connus, rendu hors écran, hôte VST3 de test |

`.\build.ps1 PrismeDspTests` compile les tests du DSP ; `PrismeRender` dessine n'importe quel mode dans un PNG, sans hôte.

## Licence

[AGPL-3.0](LICENSE). Prisme utilise [JUCE 9](https://juce.com), sous la même licence. VST est une marque de Steinberg Media Technologies GmbH. FL Studio est une marque d'Image-Line ; ce projet n'y est pas affilié.
