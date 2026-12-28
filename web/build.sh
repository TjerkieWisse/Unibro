#!/bin/bash
# Builds the web demo into one page: web/build.sh <output.html>
# Needs clang, lld, wasi-libc and libc++ for wasm32 (on Ubuntu 24.04: clang-18 lld-18 wasi-libc
# libc++-18-dev-wasm32 libc++abi-18-dev-wasm32 libclang-rt-18-dev-wasm32) and python3 with fonttools and brotli.
set -euo pipefail
cd "$(dirname "$0")/.."
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
${CLANG:-clang++-18} --target=wasm32-wasi -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -DUNI_NO_THREADS -ISource \
    web/engine.cpp Source/core/*.cpp -mexec-model=reactor -Wl,--strip-all -o "$work/engine.wasm"
python3 web/pack.py "$work/engine.wasm" "$1"
