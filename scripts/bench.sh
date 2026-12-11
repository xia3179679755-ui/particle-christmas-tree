#!/usr/bin/env bash
# 性能基准：纯 JS 逐实例路径 vs WASM 标量 vs WASM SIMD128。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
node scripts/bench.mjs
