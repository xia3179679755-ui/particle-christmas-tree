#!/usr/bin/env bash
# 构建标量与 SIMD128 两套 WASM 粒子内核。
#
# 依赖：zig 0.13.x（自带 clang 18，可直出 wasm32-freestanding，无需 Emscripten）
#   https://ziglang.org/download/
#
# 用法：
#   ZIG=/path/to/zig bash scripts/build-kernel.sh   # 或直接把 zig 放进 PATH
# 产物：
#   vendor/particle-kernel.wasm       标量版（所有支持 WASM 的设备）
#   vendor/particle-kernel-simd.wasm  向量版（运行时用 WebAssembly.validate 探测 SIMD128）
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ZIG="${ZIG:-zig}"
SRC="$ROOT/src/kernel/kernel.c"
OUT="$ROOT/vendor"

command -v "$ZIG" >/dev/null 2>&1 || { echo "找不到 zig，请设置 ZIG=/path/to/zig" >&2; exit 1; }
mkdir -p "$OUT"

# 内核导出面：Sim / PointSim / SnowSim 三大子系统
EXPORTS=(
  -Wl,--export=sim_new -Wl,--export=sim_set_active_count -Wl,--export=sim_update
  -Wl,--export=sim_ptr_pos -Wl,--export=sim_ptr_tree -Wl,--export=sim_ptr_scatter
  -Wl,--export=sim_ptr_rot -Wl,--export=sim_ptr_spin -Wl,--export=sim_ptr_base
  -Wl,--export=sim_ptr_cur -Wl,--export=sim_ptr_phase -Wl,--export=sim_ptr_tint
  -Wl,--export=sim_ptr_flags -Wl,--export=sim_ptr_slot -Wl,--export=sim_ptr_out
  -Wl,--export=sim_ptr_color -Wl,--export=sim_get_x -Wl,--export=sim_get_y -Wl,--export=sim_get_z
  -Wl,--export=psim_new -Wl,--export=psim_update
  -Wl,--export=psim_ptr_pos -Wl,--export=psim_ptr_tree -Wl,--export=psim_ptr_scatter
  -Wl,--export=psim_ptr_phase -Wl,--export=psim_ptr_base_size -Wl,--export=psim_ptr_tint
  -Wl,--export=psim_ptr_kind -Wl,--export=psim_ptr_active
  -Wl,--export=psim_ptr_out_pos -Wl,--export=psim_ptr_out_size -Wl,--export=psim_ptr_out_color
  -Wl,--export=ssim_new -Wl,--export=ssim_set_active_count -Wl,--export=ssim_update
  -Wl,--export=ssim_ptr_pos -Wl,--export=ssim_ptr_vel -Wl,--export=ssim_ptr_phase
)

COMMON=(-target wasm32-freestanding -O3 -nostdlib -Wl,--no-entry -Wl,--strip-all)

# 标量版：所有 WASM 运行时都能跑
"$ZIG" cc "${COMMON[@]}" "${EXPORTS[@]}" -o "$OUT/particle-kernel.wasm" "$SRC"

# SIMD128 版：逐元素浮点运算走 4-lane 向量指令
"$ZIG" cc "${COMMON[@]}" -mcpu=generic+simd128 "${EXPORTS[@]}" \
  -o "$OUT/particle-kernel-simd.wasm" "$SRC"

echo "构建完成："
ls -l "$OUT"/particle-kernel*.wasm

# 构建完成后同步刷新 base64 副本，保证仓库里的文本版与二进制一致
python_bin="${PYTHON:-python}"
if command -v "$python_bin" >/dev/null 2>&1; then
  "$python_bin" - "$OUT" <<'PYEOF'
import base64, os, sys
out = sys.argv[1]
for name in ('particle-kernel.wasm', 'particle-kernel-simd.wasm'):
    p = os.path.join(out, name)
    data = open(p, 'rb').read()
    b64 = base64.b64encode(data).decode('ascii')
    lines = [b64[i:i+76] for i in range(0, len(b64), 76)]
    with open(p + '.b64', 'w', encoding='utf-8', newline='\n') as f:
        f.write('# 预编译 WASM 内核（base64 编码）\n# 解码：python scripts/decode-wasm.py\n\n')
        f.write('\n'.join(lines) + '\n')
    print('已同步 base64 副本:', name)
PYEOF
fi

