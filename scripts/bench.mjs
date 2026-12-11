// 三路对比：JS 逐粒子 / Rust wasm / C wasm（含矩阵 + 颜色 + 点精灵 + 雪花）
import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))

// 基准需要真实的 three.js Object3D / InstancedMesh 才有意义。
// 仓库不内置 three.js（体积大且属第三方），按以下优先级查找：
//   1) 环境变量 THREE_MODULE 指向的本地路径
//   2) 仓库根的 node_modules/three/build/three.module.js
//   3) 项目 vendor/three.module.js（自己放进去）
async function loadThree() {
    const candidates = [
        process.env.THREE_MODULE,
        path.join(here, '../node_modules/three/build/three.module.js'),
        path.join(here, '../vendor/three.module.js'),
    ].filter(Boolean)
    for (const p of candidates) {
        try {
            return await import(pathToFileURL(p).href)
        } catch (_) { /* 继续找下一个 */ }
    }
    console.error(
        '未找到 three.js。基准需要真实 three.js 才能量出 Object3D 的开销，请任选一种方式提供：\n' +
        '  npm i three            （在仓库根安装）\n' +
        '  THREE_MODULE=/path/to/three.module.js node scripts/bench.mjs\n' +
        '  把 three.module.js 放到 vendor/ 目录'
    )
    process.exit(1)
}
const THREE = await loadThree()

const TREE = 1500, POINTS = 2360, SNOW = 1000
let seed = 987654321
const rnd = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed / 0x7fffffff }

const posTree = new Float32Array(TREE * 3), posScatter = new Float32Array(TREE * 3)
for (let i = 0; i < TREE; i++) {
  const i3 = i * 3
  posTree[i3] = rnd() * 8 - 4; posTree[i3 + 1] = rnd() * 24 - 12; posTree[i3 + 2] = rnd() * 8 - 4
  posScatter[i3] = rnd() * 30 - 15; posScatter[i3 + 1] = rnd() * 30 - 15; posScatter[i3 + 2] = rnd() * 30 - 15
}

const median = a => { const b = [...a].sort((x, y) => x - y); return b[b.length >> 1] }
const p95 = a => { const b = [...a].sort((x, y) => x - y); return b[Math.floor(b.length * 0.95)] }

function jsPath(frames) {
  const dummy = new THREE.Object3D()
  const groups = []
  for (let b = 0; b < 5; b++) {
    const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(0.5, 0.5, 0.5), new THREE.MeshBasicMaterial(), 1500)
    mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage)
    groups.push({ mesh, items: [] })
  }
  const parts = []
  for (let i = 0; i < TREE; i++) {
    const g = groups[i % 5]
    const p = {
      g, idx: g.items.length,
      posTree: new THREE.Vector3(posTree[i * 3], posTree[i * 3 + 1], posTree[i * 3 + 2]),
      position: new THREE.Vector3(), targetScale: new THREE.Vector3(),
      currentScale: new THREE.Vector3(), rotation: new THREE.Euler(rnd() * 6, rnd() * 6, rnd() * 6),
      baseScale: 0.4 + rnd() * 0.5,
    }
    p.currentScale.setScalar(p.baseScale); g.items.push(p); parts.push(p)
  }
  const snowPos = new Float32Array(SNOW * 3)
  const snowVel = new Float32Array(SNOW * 2)
  for (let i = 0; i < SNOW; i++) { snowVel[i * 2] = 0.15; snowVel[i * 2 + 1] = 0.03 }
  const dt = 1 / 60, damp = 1 - Math.exp(-2.3 * dt), sl = 1 - Math.exp(-4.5 * dt)
  const times = []
  for (let f = 0; f < frames; f++) {
    const t0 = performance.now()
    const elapsed = f * dt
    for (let i = 0; i < TREE; i++) {
      const p = parts[i]
      p.position.lerp(p.posTree, damp)
      p.rotation.x = THREE.MathUtils.lerp(p.rotation.x, 0, dt)
      p.rotation.z = THREE.MathUtils.lerp(p.rotation.z, 0, dt)
      p.rotation.y += 0.45 * dt
      p.targetScale.setScalar(p.baseScale)
      p.currentScale.lerp(p.targetScale, sl)
      dummy.position.copy(p.position); dummy.rotation.copy(p.rotation)
      dummy.scale.copy(p.currentScale); dummy.updateMatrix()
      p.g.mesh.setMatrixAt(p.idx, dummy.matrix)
    }
    for (let i = 0; i < SNOW; i++) {
      snowPos[i * 3 + 1] -= snowVel[i * 2]
      snowPos[i * 3] += Math.sin(elapsed * 1.8 + i) * snowVel[i * 2 + 1] * 0.12
      if (snowPos[i * 3 + 1] < -30) snowPos[i * 3 + 1] = 30
    }
    for (const g of groups) g.mesh.instanceMatrix.needsUpdate = true
    times.push(performance.now() - t0)
  }
  return times
}

async function cWasmPath(frames, wasmName = 'particle-kernel.wasm') {
  const bytes = await readFile(path.join(here, '../build/stage/assets/public/vendor', wasmName))
  const { instance } = await WebAssembly.instantiate(bytes, {})
  const ex = instance.exports
  const OUT_FLOATS = 5 * 1500 * 16
  const sim = ex.sim_new(TREE, OUT_FLOATS)
  const psim = ex.psim_new(POINTS)
  const ssim = ex.ssim_new(SNOW, 42)
  const treeV = new Float32Array(ex.memory.buffer, ex.sim_ptr_tree(sim), TREE * 3)
  const scatV = new Float32Array(ex.memory.buffer, ex.sim_ptr_scatter(sim), TREE * 3)
  const rot = new Float32Array(ex.memory.buffer, ex.sim_ptr_rot(sim), TREE * 3)
  const base = new Float32Array(ex.memory.buffer, ex.sim_ptr_base(sim), TREE)
  const cur = new Float32Array(ex.memory.buffer, ex.sim_ptr_cur(sim), TREE)
  const phase = new Float32Array(ex.memory.buffer, ex.sim_ptr_phase(sim), TREE)
  const tint = new Float32Array(ex.memory.buffer, ex.sim_ptr_tint(sim), TREE)
  const flags = new Uint8Array(ex.memory.buffer, ex.sim_ptr_flags(sim), TREE * 2)
  const slot = new Uint32Array(ex.memory.buffer, ex.sim_ptr_slot(sim), TREE)
  const out = new Float32Array(ex.memory.buffer, ex.sim_ptr_out(sim), OUT_FLOATS)
  const color = new Float32Array(ex.memory.buffer, ex.sim_ptr_color(sim), (OUT_FLOATS >> 4) * 3)
  const pOutPos = new Float32Array(ex.memory.buffer, ex.psim_ptr_out_pos(psim), POINTS * 3)
  const pOutSize = new Float32Array(ex.memory.buffer, ex.psim_ptr_out_size(psim), POINTS)
  const pOutCol = new Float32Array(ex.memory.buffer, ex.psim_ptr_out_color(psim), POINTS * 3)
  const sPos = new Float32Array(ex.memory.buffer, ex.ssim_ptr_pos(ssim), SNOW * 3)

  treeV.set(posTree); scatV.set(posScatter)
  const groups = []
  for (let b = 0; b < 5; b++) {
    const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(0.5, 0.5, 0.5), new THREE.MeshBasicMaterial(), 1500)
    mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage)
    mesh.instanceColor = new THREE.InstancedBufferAttribute(new Float32Array(1500 * 3), 3)
    mesh.instanceColor.setUsage(THREE.DynamicDrawUsage)
    groups.push({ mesh, kernelBase: b * 1500 * 16, count: 0 })
  }
  for (let i = 0; i < TREE; i++) {
    const b = i % 5
    slot[i] = b * 1500 * 16 + groups[b].count * 16
    base[i] = 0.4 + rnd() * 0.5; cur[i] = base[i]; phase[i] = rnd() * 6; tint[i] = 0.52
    rot[i * 3] = rnd() * 6; rot[i * 3 + 1] = rnd() * 6; rot[i * 3 + 2] = rnd() * 6
    flags[i * 2] = 1; flags[i * 2 + 1] = 0
    groups[b].count++
  }
  ex.sim_set_active_count(sim, TREE)
  const pAct = new Uint8Array(ex.memory.buffer, ex.psim_ptr_active(psim), POINTS)
  pAct.fill(1)
  const ptBuf = new Float32Array(POINTS * 3)
  const ptSize = new Float32Array(POINTS)
  const ptCol = new Float32Array(POINTS * 3)
  const snowBuf = new Float32Array(SNOW * 3)

  const dt = 1 / 60, times = []
  for (let f = 0; f < frames; f++) {
    const t0 = performance.now()
    const el = f * dt
    ex.sim_update(sim, dt, 0, el)
    ex.psim_update(psim, dt, 0, el)
    ex.ssim_update(ssim, dt, el)
    for (const g of groups) {
      g.mesh.instanceMatrix.array.set(out.subarray(g.kernelBase, g.kernelBase + g.count * 16))
      const cBase = (g.kernelBase >> 4) * 3
      g.mesh.instanceColor.array.set(color.subarray(cBase, cBase + g.count * 3))
      g.mesh.instanceMatrix.needsUpdate = true
      g.mesh.instanceColor.needsUpdate = true
    }
    ptBuf.set(pOutPos); ptSize.set(pOutSize); ptCol.set(pOutCol); snowBuf.set(sPos)
    times.push(performance.now() - t0)
  }
  return times
}

jsPath(20); await cWasmPath(20, 'particle-kernel.wasm'); await cWasmPath(20, 'particle-kernel-simd.wasm')
const jsT = jsPath(180)
const cT = await cWasmPath(180, 'particle-kernel.wasm')
const sT = await cWasmPath(180, 'particle-kernel-simd.wasm')

console.log(JSON.stringify({
  three: THREE.REVISION,
  ornaments: TREE, points: POINTS, snow: SNOW,
  js_ornaments_snow: { med: +median(jsT).toFixed(4), p95: +p95(jsT).toFixed(4) },
  c_scalar_4860_particles: { med: +median(cT).toFixed(4), p95: +p95(cT).toFixed(4) },
  c_simd128_4860_particles: { med: +median(sT).toFixed(4), p95: +p95(sT).toFixed(4) },
  speedup_scalar: +(median(jsT) / median(cT)).toFixed(2),
  speedup_simd128: +(median(jsT) / median(sT)).toFixed(2),
}, null, 2))
