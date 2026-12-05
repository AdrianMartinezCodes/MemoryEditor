#!/bin/sh -e
# Builds everything into ./build. To also put MemoryEditor on your PATH:
#   sudo cmake --install build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
echo "Built build/MemoryEditor. Run it with: sudo ./build/MemoryEditor"
