#!/usr/bin/env bash
# 构建 Rust/WASM 粒子内核并放入 Web 资源目录。
# Rust 工具链与 cargO 目录都在仓库内（_tools/），不污染系统环境。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export CARGO_HOME="$ROOT/_tools/cargo"
export RUSTUP_HOME="$ROOT/_tools/rustup"
export PATH="$CARGO_HOME/bin:$PATH"

cd "$ROOT/rust/particle-kernel"
cargo build --release --target wasm32-unknown-unknown

OUT="$ROOT/build/stage/assets/public/vendor/particle-kernel.wasm"
cp target/wasm32-unknown-unknown/release/particle_kernel.wasm "$OUT"
echo "内核已输出：$OUT"
ls -l "$OUT"
