// 把 src/app 的 web 产物同步到 Capacitor 的 webDir（dist/）。
// Capacitor 只认 dist 这个目录，所以需要一层复制。
import { cp, rm, mkdir, readdir, stat } from 'node:fs/promises'
import { existsSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import path from 'node:path'

const here = path.dirname(fileURLToPath(import.meta.url))
const src = path.resolve(here, '../src/app')
const dist = path.resolve(here, 'dist')

if (!existsSync(src)) {
  console.error('[build-web] 找不到 web 源目录：', src)
  process.exit(1)
}

// 内核 wasm 与外部资源需要先放到 src/app/vendor 下，见 README「准备外部资源」
for (const required of ['vendor/three.module.js', 'vendor/particle-kernel.wasm']) {
  if (!existsSync(path.join(src, required))) {
    console.warn('[build-web] 缺少资源：', required, '——构建出的应用会回落或无法渲染')
  }
}

await rm(dist, { recursive: true, force: true })
await mkdir(dist, { recursive: true })
await cp(src, dist, { recursive: true })

async function totalSize (dir) {
  let sum = 0
  for (const entry of await readdir(dir, { withFileTypes: true })) {
    const p = path.join(dir, entry.name)
    if (entry.isDirectory()) sum += await totalSize(p)
    else sum += (await stat(p)).size
  }
  return sum
}

const bytes = await totalSize(dist)
console.log('[build-web] 已同步', src, '->', dist)
console.log('[build-web] 体积', (bytes / 1048576).toFixed(1), 'MB')
