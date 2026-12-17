#!/bin/sh
# Build the native Linux tools, validate, then update the distributable folder.
set -eu
cd -- "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build/linux --parallel "$(getconf _NPROCESSORS_ONLN)"
ctest --test-dir build/linux --output-on-failure
cmake --install build/linux --prefix Release/Linux
tar -czf Release/ModRelay-Linux-$(uname -m).tar.gz -C Release Linux
