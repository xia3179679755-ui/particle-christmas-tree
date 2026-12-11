// 真实规模测试：1500 饰品（5 批次各 1500 容量）+ 2360 点精灵（星尘 + 灯串）+ 1000 雪花
// 验证内存布局、slot 0 不被未用槽位覆盖、以及位置向目标收敛。
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const bytes = await readFile(path.join(here, '../vendor/particle-kernel.wasm'))
const { instance } = await WebAssembly.instantiate(bytes, {})
const ex = instance.exports

const CAP = 1500
const OUT = CAP * 5 * 16
const POINTS = 2360
const SNOW = 1000

const memBefore = ex.memory.buffer.byteLength
const sim = ex.sim_new(CAP, OUT)
const psim = ex.psim_new(POINTS)
const ssim = ex.ssim_new(SNOW, 42)
const memAfter = ex.memory.buffer.byteLength

const tree = new Float32Array(ex.memory.buffer, ex.sim_ptr_tree(sim), CAP * 3)
const scat = new Float32Array(ex.memory.buffer, ex.sim_ptr_scatter(sim), CAP * 3)
const pos = new Float32Array(ex.memory.buffer, ex.sim_ptr_pos(sim), CAP * 3)
const base = new Float32Array(ex.memory.buffer, ex.sim_ptr_base(sim), CAP)
const cur = new Float32Array(ex.memory.buffer, ex.sim_ptr_cur(sim), CAP)
const phase = new Float32Array(ex.memory.buffer, ex.sim_ptr_phase(sim), CAP)
const tint = new Float32Array(ex.memory.buffer, ex.sim_ptr_tint(sim), CAP)
const flags = new Uint8Array(ex.memory.buffer, ex.sim_ptr_flags(sim), CAP * 2)
const slot = new Uint32Array(ex.memory.buffer, ex.sim_ptr_slot(sim), CAP)
const out = new Float32Array(ex.memory.buffer, ex.sim_ptr_out(sim), OUT)
const color = new Float32Array(ex.memory.buffer, ex.sim_ptr_color(sim), (OUT >> 4) * 3)

const bases = [0, 1, 2, 3, 4].map(i => i * CAP * 16)
const counts = [0, 0, 0, 0, 0]
for (let i = 0; i < CAP; i++) {
  const b = i % 5
  slot[i] = bases[b] + counts[b] * 16
  counts[b]++
  const t = Math.pow(Math.random(), 0.8)
  const h = 24, y = t * h - h / 2
  const rMax = Math.max(0.5, 8 * (1 - t))
  const angle = t * 50 * Math.PI + Math.random() * Math.PI
  const r = rMax * (0.8 + Math.random() * 0.4)
  tree[i * 3] = Math.cos(angle) * r; tree[i * 3 + 1] = y; tree[i * 3 + 2] = Math.sin(angle) * r
  scat[i * 3] = Math.random() * 20 - 10; scat[i * 3 + 1] = Math.random() * 20 - 10; scat[i * 3 + 2] = Math.random() * 20 - 10
  base[i] = 0.4 + Math.random() * 0.5; cur[i] = base[i]; phase[i] = Math.random() * 6; tint[i] = 0.52
  flags[i * 2] = 1; flags[i * 2 + 1] = 0
}
ex.sim_set_active_count(sim, CAP)

const pTree = new Float32Array(ex.memory.buffer, ex.psim_ptr_tree(psim), POINTS * 3)
const pScat = new Float32Array(ex.memory.buffer, ex.psim_ptr_scatter(psim), POINTS * 3)
const pKind = new Uint8Array(ex.memory.buffer, ex.psim_ptr_kind(psim), POINTS)
const pAct = new Uint8Array(ex.memory.buffer, ex.psim_ptr_active(psim), POINTS)
const pSize = new Float32Array(ex.memory.buffer, ex.psim_ptr_base_size(psim), POINTS)
for (let i = 0; i < POINTS; i++) {
  pTree[i * 3] = Math.random() * 8 - 4; pTree[i * 3 + 1] = Math.random() * 24 - 12; pTree[i * 3 + 2] = Math.random() * 8 - 4
  pScat[i * 3] = Math.random() * 30 - 15; pScat[i * 3 + 1] = Math.random() * 30 - 15; pScat[i * 3 + 2] = Math.random() * 30 - 15
  pKind[i] = i < 2000 ? 0 : 1
  pAct[i] = 1
  pSize[i] = 1.0
}

for (let f = 0; f < 240; f++) {
  ex.sim_update(sim, 1 / 60, 0, f / 60)
  ex.psim_update(psim, 1 / 60, 0, f / 60)
  ex.ssim_update(ssim, 1 / 60, f / 60)
}

let maxDrift = 0
for (let i = 0; i < CAP; i++) {
  const d = Math.hypot(pos[i * 3] - tree[i * 3], pos[i * 3 + 1] - tree[i * 3 + 1], pos[i * 3 + 2] - tree[i * 3 + 2])
  if (d > maxDrift) maxDrift = d
}

let overflow = 0
for (let i = 0; i < CAP; i++) {
  if (slot[i] / 16 >= OUT / 16) overflow++
}

const summary = {
  memBefore,
  memAfter,
  grew: memAfter !== memBefore,
  ornaments: CAP,
  points: POINTS,
  snow: SNOW,
  maxPositionDrift: +maxDrift.toFixed(6),
  firstMatrix: Array.from(out.slice(0, 4)).map(v => +v.toFixed(4)),
  firstTranslation: Array.from(out.slice(12, 16)).map(v => +v.toFixed(4)),
  slotOverflow: overflow,
  colorFirst6: Array.from(color.slice(0, 6)).map(v => +v.toFixed(3)),
  pass: maxDrift < 0.01 && out[15] === 1 && color[0] > 0.5 && overflow === 0,
}
console.log(JSON.stringify(summary, null, 2))
if (!summary.pass) process.exit(1)
