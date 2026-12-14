#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Emit a reproducible host-ABI report. Never label this output as target RAM usage.
set -eu
BUILD_DIR="${1:-build}"
OUT="${2:-$BUILD_DIR/memory-report.txt}"
mkdir -p "$(dirname "$OUT")"
{
    echo "CHOPPAH SDK memory report"
    echo "scope: host ABI and host static-library size; not FM-1 target measurements"
    echo "compiler: $(${CC:-cc} --version | head -1)"
    echo
    "$BUILD_DIR/choppah_sdk_memory_report"
    echo
    for lib in "$BUILD_DIR"/libchoppah_*.a; do
        [ -f "$lib" ] || continue
        echo "== $(basename "$lib"): host archive section sizes =="
        size -A "$lib" || true
    done
    if [ -f "$BUILD_DIR/libchoppah_engine.a" ]; then
        echo
        echo "== Largest host engine archive symbols (top 60) =="
        nm -S --size-sort --radix=d "$BUILD_DIR/libchoppah_engine.a" 2>/dev/null | tail -60 || true
    fi
} > "$OUT"
cat "$OUT"
