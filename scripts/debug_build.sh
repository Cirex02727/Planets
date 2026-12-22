#!/usr/bin/env bash
set -e

cmake -B build/Debug/Linux -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/Debug/Linux -j$(nproc)

# Copia compile_commands.json nella root per IntelliSense / clangd
cp -f build/Debug/Linux/compile_commands.json .
