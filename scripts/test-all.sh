#!/usr/bin/env bash
# 内核回归：矩阵语义对齐、SIMD 一致性、真实规模边界。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "== 1/2 单元级：矩阵与颜色 =="
node scripts/test-kernel.mjs

echo
echo "== 2/2 全规模：槽位边界与位置收敛 =="
node scripts/test-kernel-scale.mjs

echo
echo "全部通过。"
