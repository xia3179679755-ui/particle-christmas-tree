// C 内核正确性验证：矩阵与 three.js 语义逐元素对齐、未注册槽位不污染 slot 0、
// 颜色通道落在安全区间，同时覆盖 PointSim 与 SnowSim。
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const targets = ['particle-kernel.wasm', 'particle-kernel-simd.wasm']
const results = []

for (const wasmName of targets) {
  const wasmPath = path.join(here, '../vendor', wasmName)
  const bytes = await readFile(wasmPath)
  const { instance } = await WebAssembly.instantiate(bytes, {})
  const ex = instance.exports

const TOTAL_ALLOC = 64
const ACTIVE_N = 8
const sim = ex.sim_new(TOTAL_ALLOC, TOTAL_ALLOC * 16)
if (!sim) throw new Error('sim_new returned 0')

const tree = new Float32Array(ex.memory.buffer, ex.sim_ptr_tree(sim), TOTAL_ALLOC * 3)
const scatter = new Float32Array(ex.memory.buffer, ex.sim_ptr_scatter(sim), TOTAL_ALLOC * 3)
const rot = new Float32Array(ex.memory.buffer, ex.sim_ptr_rot(sim), TOTAL_ALLOC * 3)
const spin = new Float32Array(ex.memory.buffer, ex.sim_ptr_spin(sim), TOTAL_ALLOC * 3)
const base = new Float32Array(ex.memory.buffer, ex.sim_ptr_base(sim), TOTAL_ALLOC)
const cur = new Float32Array(ex.memory.buffer, ex.sim_ptr_cur(sim), TOTAL_ALLOC)
const phase = new Float32Array(ex.memory.buffer, ex.sim_ptr_phase(sim), TOTAL_ALLOC)
const tint = new Float32Array(ex.memory.buffer, ex.sim_ptr_tint(sim), TOTAL_ALLOC)
const flags = new Uint8Array(ex.memory.buffer, ex.sim_ptr_flags(sim), TOTAL_ALLOC * 2)
const slot = new Uint32Array(ex.memory.buffer, ex.sim_ptr_slot(sim), TOTAL_ALLOC)
const out = new Float32Array(ex.memory.buffer, ex.sim_ptr_out(sim), TOTAL_ALLOC * 16)
const color = new Float32Array(ex.memory.buffer, ex.sim_ptr_color(sim), TOTAL_ALLOC * 3)

let seed = 12345
const rnd = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed / 0x7fffffff }

for (let i = 0; i < ACTIVE_N; i++) {
  const i3 = i * 3
  slot[i] = i * 16
  tree[i3] = rnd() * 4 - 2; tree[i3 + 1] = rnd() * 4 - 2; tree[i3 + 2] = rnd() * 4 - 2
  scatter[i3] = rnd() * 10 - 5; scatter[i3 + 1] = rnd() * 10 - 5; scatter[i3 + 2] = rnd() * 10 - 5
  rot[i3] = rnd() * 6; rot[i3 + 1] = rnd() * 6; rot[i3 + 2] = rnd() * 6
  spin[i3] = rnd() - 0.5; spin[i3 + 1] = rnd() - 0.5; spin[i3 + 2] = rnd() - 0.5
  base[i] = 0.4 + rnd() * 0.5; cur[i] = base[i]; phase[i] = rnd() * 6; tint[i] = 0.5
  flags[i * 2] = 1; flags[i * 2 + 1] = 0
}
// 即使不调用 sim_set_active_count，未注册槽位 8..63 也绝不应把 slot 0 清零

function damp(rate, dt) {
  const x = rate * dt
  if (x <= 0) return 0
  if (x >= 6) return 1
  const x2 = x * x
  const num = x + 0.5 * x2 + 0.16666667 * x2 * x
  return num / (1 + num)
}

function refCompose(px, py, pz, ex_, ey, ez, s) {
  const c1 = Math.cos(ex_ * 0.5), c2 = Math.cos(ey * 0.5), c3 = Math.cos(ez * 0.5)
  const s1 = Math.sin(ex_ * 0.5), s2 = Math.sin(ey * 0.5), s3 = Math.sin(ez * 0.5)
  const qx = s1 * c2 * c3 + c1 * s2 * s3, qy = c1 * s2 * c3 - s1 * c2 * s3
  const qz = c1 * c2 * s3 + s1 * s2 * c3, qw = c1 * c2 * c3 - s1 * s2 * s3
  const x2 = qx + qx, y2 = qy + qy, z2 = qz + qz
  const xx = qx * x2, xy = qx * y2, xz = qx * z2, yy = qy * y2, yz = qy * z2, zz = qz * z2
  const wx = qw * x2, wy = qw * y2, wz = qw * z2
  return [(1 - (yy + zz)) * s, (xy + wz) * s, (xz - wy) * s, 0, (xy - wz) * s, (1 - (xx + zz)) * s, (yz + wx) * s, 0, (xz + wy) * s, (yz - wx) * s, (1 - (xx + yy)) * s, 0, px, py, pz, 1]
}

const dt = 1 / 60
const elapsed = 3.25
const rot0 = Float32Array.from(rot)
const vis = ex.sim_update(sim, dt, 0, elapsed)

let maxErr = 0
const lp = damp(2.3, dt), lr = damp(1.4, dt)
for (let i = 0; i < ACTIVE_N; i++) {
  const i3 = i * 3
  const px = tree[i3] * lp
  const py = tree[i3 + 1] * lp + 0.045 * Math.sin(elapsed * 1.25 + phase[i])
  const pz = tree[i3 + 2] * lp
  const rx = rot0[i3] + (0 - rot0[i3]) * lr
  const rz = rot0[i3 + 2] + (0 - rot0[i3 + 2]) * lr
  const ry = rot0[i3 + 1] + 0.45 * dt
  const ref = refCompose(px, py, pz, rx, ry, rz, base[i])
  for (let k = 0; k < 16; k++) maxErr = Math.max(maxErr, Math.abs(ref[k] - out[i * 16 + k]))
}

const slot0UntouchedByUnused = out[15] === 1.0 && color[0] > 0.5

let colorOk = true
for (let i = 0; i < ACTIVE_N; i++) {
  const r = color[i * 3], g = color[i * 3 + 1], b = color[i * 3 + 2]
  if (!(r > 0.5 && r <= 1.26 && g > 0.5 && g <= 1.26 && b > 0.4 && b <= 1.26)) colorOk = false
}

// 显式测试 active_count + 隐藏路径
ex.sim_set_active_count(sim, ACTIVE_N)
flags[0] = 0
const vis2 = ex.sim_update(sim, dt, 0, 3.3)
let zeroOk = true
for (let k = 0; k < 16; k++) if (out[k] !== 0) zeroOk = false
if (color[0] !== 0 || color[1] !== 0 || color[2] !== 0) colorOk = false

// 测试 PointSim 与 SnowSim
const psim = ex.psim_new(16)
const pActive = new Uint8Array(ex.memory.buffer, ex.psim_ptr_active(psim), 16)
const pKind = new Uint8Array(ex.memory.buffer, ex.psim_ptr_kind(psim), 16)
const pSize = new Float32Array(ex.memory.buffer, ex.psim_ptr_base_size(psim), 16)
const pOutSize = new Float32Array(ex.memory.buffer, ex.psim_ptr_out_size(psim), 16)
for (let i = 0; i < 16; i++) {
  pActive[i] = 1
  pKind[i] = i < 8 ? 0 : 1 // 8 dust + 8 garland
  pSize[i] = 1.0
}
const pVisTree = ex.psim_update(psim, dt, 0, 1.0)
const pVisScatter = ex.psim_update(psim, dt, 1, 1.0)

const ssim = ex.ssim_new(4, 12345)
const sPos = new Float32Array(ex.memory.buffer, ex.ssim_ptr_pos(ssim), 12)
const sVel = new Float32Array(ex.memory.buffer, ex.ssim_ptr_vel(ssim), 8)
sPos[1] = -29.99; sVel[0] = 0.2; sVel[1] = 0.05
ex.ssim_update(ssim, dt, 1.0)
const snowWrapped = sPos[1] === 30.0

  const result = {
    kernel: wasmName.includes('simd') ? 'c-simd128' : 'c-scalar',
    file: wasmName,
    bytes: bytes.length,
    exports: Object.keys(ex).length,
    visible: vis,
    visibleAfterDisable: vis2,
    maxMatrixError: maxErr,
    slot0UntouchedByUnused,
    hiddenWritesZero: zeroOk,
    colorInRange: colorOk,
    pVisTree,
    pVisScatter,
    snowWrapped,
    pass: maxErr < 1e-4 && slot0UntouchedByUnused && zeroOk && colorOk &&
          vis === ACTIVE_N && vis2 === ACTIVE_N - 1 &&
          pVisTree === 9 && pVisScatter === 16 && snowWrapped && pOutSize[8] > 0,
  }
  results.push(result)
}

console.log(JSON.stringify(results, null, 2))
if (results.some(r => !r.pass)) process.exit(1)
