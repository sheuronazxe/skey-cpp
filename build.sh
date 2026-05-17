#!/bin/bash
set -e

echo "========================================"
echo "  Skey C++ Build Script"
echo "========================================"
echo

if ! command -v cmake &> /dev/null; then
    echo "Error: cmake not found"
    echo "Install: sudo apt install cmake build-essential"
    exit 1
fi

echo "Building..."
echo

mkdir -p build
cd build

echo "Configuring CMake..."
cmake .. -DCMAKE_BUILD_TYPE=Release
if [ $? -ne 0 ]; then
    echo "CMake configuration failed"
    exit 1
fi

echo
echo "Compiling..."
cmake --build . --config Release -j$(nproc)
if [ $? -ne 0 ]; then
    echo "Build failed"
    exit 1
fi

echo
echo "========================================"
echo "  Build successful!"
echo "========================================"
echo
echo "Executable: build/skey"
echo
echo "Usage:"
echo "  ./build/skey audio.mp3"
echo "  ./build/skey audio.wav"
echo "  ./build/skey audio.flac"
echo

cd ..