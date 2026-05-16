# skey-cpp

C++ port of [S-KEY](https://github.com/deezer/skey), a state-of-the-art automatic **musical key detection** tool from audio recordings. Runs the original ONNX-exported neural network with no Python dependencies.

Supports `.wav`, `.mp3`, and `.flac` files. Outputs the detected musical key (e.g. "C Major", "A minor") with confidence score and top-3 predictions.

## Attribution

This project is a C++ port of **[deezer/skey](https://github.com/deezer/skey)** by Yuexuan Kong et al. The neural network model and all associated weights are from the original project.

> **S-KEY: Self-supervised Learning of Major and Minor Keys from Audio**
> Yuexuan Kong, Gabriel Meseguer-Brocal, Vincent Lostanlen, Mathieu Lagrange, Romain Hennequin
> [arXiv:2501.12907](https://arxiv.org/abs/2501.12907) | [ICASSP 2025](https://ieeexplore.ieee.org/xpl/conhome/10887540/proceeding)

Original code is MIT-licensed.

## Build

### Linux / macOS

```bash
chmod +x build.sh
./build.sh
```

### Windows

```bat
build.bat
```

Both scripts automatically download [ONNX Runtime](https://github.com/microsoft/onnxruntime) and the required audio decoding headers (`dr_wav`, `dr_flac`, `minimp3`).

**Requirements:** CMake 3.15+, a C++17 compiler (GCC, Clang, or MSVC).

## Usage

```bash
./build/skey audio.mp3
./build/skey audio.wav
./build/skey audio.flac
```

### Example output

```
Loaded: song.mp3
Sample rate: 22050 Hz
Duration: 213.4 s
Analyzing 3 segment(s)...
  Segment 1: start=17.5s
  Segment 2: start=88.2s
  Segment 3: start=158.9s

Key: D# Major
Confidence: 87.3%

Top 3:
  D# Major: 87.3%
  C minor: 5.1%
  A# Major: 3.2%
```

## How it works

1. Loads and decodes the audio file
2. Normalizes and resamples to 22,050 Hz mono
3. Splits into up to 3 segments of 15 seconds each
4. Runs each segment through the S-KEY neural network (VQT + ChromaNet) via ONNX Runtime
5. Averages predictions and outputs the detected key

The model classifies audio into 24 classes: 12 major keys and 12 minor keys.

## License

This C++ port has no explicit license. The original S-KEY model and code from [deezer/skey](https://github.com/deezer/skey) are MIT-licensed.
