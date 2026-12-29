#!/usr/bin/env bash
# Build REDRIVER2 for 3DS with the local devkitPro toolchain.
# Usage: ./build.sh [all|cia|clean]
set -e
cd "$(dirname "$0")"

# Complete devkitPro (devkitARM + libctru + citro3d/citro2d + tools).
PROJECT_ROOT="$(cd ../../.. && pwd)"
if [ -z "${DEVKITPRO:-}" ] || [ ! -f "$DEVKITPRO/devkitARM/3ds_rules" ]; then
    export DEVKITPRO="$PROJECT_ROOT/devkitPro-local"
fi
export DEVKITARM=$DEVKITPRO/devkitARM
export CTRULIB=$DEVKITPRO/libctru
export PATH="$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH"

make -j4 "${1:-all}"
