#!/usr/bin/env bash
set -e

cmake -B build/Release/Linux -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/Release/Linux -j$(nproc)

# Copia compile_commands.json nella root per IntelliSense / clangd
cp -f build/Release/Linux/compile_commands.json .
