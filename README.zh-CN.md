# 🎄 粒子圣诞树 · Android

一棵用 WebGL2 实时算出来的 3D 圣诞树，装进 Android APK 里。

[English](README.md) · **简体中文**

[![在线预览](https://img.shields.io/badge/%E2%96%B6%20%E5%9C%A8%E7%BA%BF%E9%A2%84%E8%A7%88-%E7%AB%8B%E5%8D%B3%E8%AF%95%E7%8E%A9-2ea44f?style=for-the-badge&logo=googlechrome&logoColor=white)](https://xia3179679755-ui.github.io/particle-christmas-tree/)
[![下载 APK](https://img.shields.io/badge/%E2%AC%87%20%E4%B8%8B%E8%BD%BD-APK%2012.4%20MB-blue?style=for-the-badge&logo=android&logoColor=white)](https://github.com/xia3179679755-ui/particle-christmas-tree/releases/latest/download/particle-christmas-tree.apk)

[![Android](https://img.shields.io/badge/Android-7.0%2B-3DDC84?logo=android&logoColor=white&style=flat-square)](https://developer.android.com)
[![WebGL2](https://img.shields.io/badge/WebGL-2.0-990000?style=flat-square)](https://www.khronos.org/webgl/)
[![WebAssembly](https://img.shields.io/badge/WebAssembly-SIMD128-654FF0?logo=webassembly&logoColor=white&style=flat-square)](https://webassembly.org/)
[![C](https://img.shields.io/badge/C-freestanding-A8B9CC?logo=c&logoColor=white&style=flat-square)](https://en.wikipedia.org/wiki/C_(programming_language))
[![License](https://img.shields.io/badge/License-MIT-yellow?style=flat-square)](LICENSE)

[![Offline](https://img.shields.io/badge/runtime-0%20network-success?style=flat-square)](#完全离线)
[![Particles](https://img.shields.io/badge/particles-5100-ff69b4?style=flat-square)](#粒子构成)
[![Kernel](https://img.shields.io/badge/kernel-C%20%E2%86%92%20WASM-654FF0?style=flat-square)](#为什么把内核写成-c)
[![Gesture](https://img.shields.io/badge/gesture-MediaPipe-0097A7?style=flat-square)](#手势控制)

---

## 它是什么

不是贴图，不是视频，不是预渲染序列帧。整棵树由 **5100 个独立粒子** 在每帧实时计算位置、旋转、缩放、颜色，再合成 4×4 矩阵交给 GPU。

所以它能：

- 呼吸——粒子在树形与散开体积之间做阻尼插值
- 爆散——整棵树炸成星云，靠得越远越亮
- 跟随——张开手掌，树会跟着你手腕的方向转
- 挂照片——导入的照片变成带金框的拍立得，贴在树的螺旋上

支持触控和摄像头手势两套输入，完全离线运行。

## 在线预览

**直接在浏览器里试玩，不需要安装任何东西：**

### ▶ https://xia3179679755-ui.github.io/particle-christmas-tree/

所有内容都在页面内本地运行：three.js、MediaPipe 手势模型、WASM 内核全部从同源加载。摄像头手势需要先有用户操作 —— 在应用内点击「开启手势」后浏览器才会询问权限。

预览页跑的就是 APK 里同一套代码。

---

## 演示

| 聚拢 | 散开 |
|:---:|:---:|
| <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-main.jpg" width="280"> | <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-scatter.jpg" width="280"> |

| 查看照片 | 触控与按钮 |
|:---:|:---:|
| <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-focus.jpg" width="280"> | <img src="https://raw.githubusercontent.com/xia3179679755-ui/particle-christmas-tree/main/docs/preview/tree-ui.jpg" width="280"> |

<sub>430×932 手机视口实机截图</sub>

## 三档状态

底部三个按钮，或者用对应手势：

| 按钮 | 手势 | 效果 |
|:---:|---|---|
| 🎄 聚拢 | 握拳 | 粒子收束成一棵树，缓慢自转 |
| ✨ 散开 | 张开手掌 | 粒子爆散成球壳，跟随手的朝向旋转 |
| 🔍 看照片 | 拇指食指捏合 | 随机聚焦一张已上传的照片，推到镜头前 |

触控替代方案：拖动旋转，双击在聚拢与散开之间切换。

## 粒子构成

| 层 | 数量 | 实现 |
|---|---:|---|
| 树饰品 | 1500 | `InstancedMesh`，5 种材质批次（绿盒 / 金盒 / 金球 / 红球 / 拐杖糖） |
| 星尘 | 2000 | GPU Point + Soft-Bokeh Shader |
| 灯串 | 360 | 同上，沿树的螺旋分布，暖色 |
| 远景星空 | 240 | 同上，固定在天球上 |
| 雪花 | 1000 | GPU Point，独立下落与横向摆动 |
| **合计** | **5100** | 全部由 WASM 内核驱动 |

饰品用 `InstancedMesh` 合批，draw call 从数千降到个位数；星尘、灯串、星空和雪花改用点精灵，每个粒子只提交 1 个顶点，而不是几何体的几十个。

## 为什么把内核写成 C

5100 个粒子每帧都要重算矩阵，这件事在 JS 里做会把主线程拖死——`Object3D.updateMatrix()` 路径上有大量临时对象与方法调用。

所以核心仿真搬进了 **freestanding C 编译成的 WebAssembly**：不链接 libc，三角函数用 minimax 多项式自己实现，内存用 `__builtin_wasm_memory_grow` 手动扩展。`zig cc` 直接输出 `wasm32-freestanding`，标量与 SIMD128 两份，运行时用 `WebAssembly.validate` 探测后择优加载。

| 方案 | 相对速度 | 产物 |
|---|---:|---:|
| 纯 JS + `Object3D.updateMatrix()` | 1.00× | — |
| Rust → WASM | ~5.8× | 30.7 KB |
| **C → WASM（采用）** | **~6.3–6.9×** | **13.8 KB** |
| C → WASM + SIMD128 | 更快 | 14.3 KB |

> 基准：Chromium + three.js r160，412×915 视口，被测负载为 1500 饰品 + 2360 点精灵 + 1000 雪花 = **4860**（星空的 240 颗是独立 Points 系统，不计入内核主循环）。
> 主线程每帧回调：JS 0.90 ms（p95 1.50）→ 内核 0.60 ms（p95 1.00），**降 33%**。
> 两条路径都锁 60 fps，实际收益是主线程余量和低端机掉帧率。

Rust 版留在 [`src/kernel-rust/`](src/kernel-rust/)，矩阵语义与 C 版完全一致，用来横向比较两种语言的产物大小与代码量。

### 内核管什么

`kernel.c` 里有三个子系统，共用一块线性内存，**JS 侧零拷贝**——全是 TypedArray 视图，没有序列化，没有 GC 压力：

| 子系统 | 规模 | 职责 |
|---|---:|---|
| `Sim` | 1500 | 位置 / 旋转 / 缩放阻尼插值，列主序 4×4 矩阵合成，逐实例微闪着色 |
| `PointSim` | 2000 + 360 + 240 | 星尘、灯串、星空的点精灵位置与颜色 |
| `SnowSim` | 1000 | xorshift32 确定性伪随机 + 快速 sin 的雪花飘落 |

矩阵合成严格复刻 three.js 的 `Matrix4.compose(position, quaternion, scale)` 与 `Euler(order="XYZ")`，逐元素误差 **8.9e-6**（f32 精度上限）。测试会逐元素比对，防止重构时出现肉眼难察觉的偏移。

## 用了哪些语言，为什么用

五种语言，各自负责一层问题，没有一个是顺手加进来的。

| 语言 | 负责什么 | 为什么用它 |
|---|---|---|
| **C**（freestanding，编译到 WASM） | 仿真内核：位置 / 旋转 / 缩放插值、4×4 矩阵合成、逐实例着色、点精灵与雪花物理。每帧 5100 个粒子。 | 这段代码每秒要在浏览器沙箱里跑 60 次。C 能编译出最小、最可预测的机器码：13.8 KB 产物，无运行时、无垃圾回收、无隐式分配。用 freestanding 方式写（不链接 libc、三角函数自己实现、内存手动扩展）才能把体积压到秒开，也让编译器对热循环有完全优化空间。 |
| **GLSL**（内嵌在页面里） | 屏幕上每一个像素：亮部提取、Dual-Kawase 降/升采样、ACES 色调映射、照片直出与锐化、软焦散景点精灵、星闪与雪花。 | 着色天然并行 —— 每个像素或顶点一次调用。CPU 语言无法表达这种并行；GLSL 在 GPU 上千条通道同时执行，而且是图形管线唯一接受的语言。 |
| **JavaScript**（ES Module） | 调度层：Three.js 场景图、WASM 内存桥、手势状态机、IndexedDB 相册、触控输入、界面行为。 | 浏览器原生只能执行这一种语言。它负责所有必须响应事件的部分 —— 指针移动、摄像头帧、用户点击 —— 并通过零拷贝的 TypedArray 视图与 WASM 内核通信，而不是复制数据。 |
| **HTML + CSS** | 结构与呈现：布局、响应式断点、控制面板、安全区内边距、状态浮层。 | 界面布局是声明式、可访问性问题。原生 HTML 免费提供语义、焦点顺序和读屏支持；CSS 处理响应式缩放与动画，不需要一行命令式代码。 |
| **Python + Shell + Node.js** | 只用于构建与验证，不随产品发布：驱动 `zig cc`、逐元素比对矩阵与 Three.js 语义、基准测试三套实现、重打包 APK。 | 这些只在开发者机器上跑一次，可读性和可审计性远比速度重要。Python 读写 zip 归档与二进制块清楚；Shell 把工具链串起来；Node.js 让回归测试能加载真实的 WASM 二进制并测出真实耗时。都不进入用户侧。 |
| **Rust**（对比轨道） | 同一套仿真内核，独立写的第二版，用于语言对比。 | 保留一份同算法的第二种实现，能把「选这门语言的代价」变成可测量的事实而不是假设：语义一致，产物体积与代码量不同。不随应用发布。 |

### 热路径为什么是 C 而不是 JavaScript

内核每帧要重算 5100 个变换。在 JavaScript 里每个变换都要走 `Object3D.updateMatrix()`：欧拉角转四元数、组装矩阵、若干属性拷贝 —— 全程产生垃圾回收器最终必须回收的临时对象。实测这条路径比同样的算术在 C 里编译成 WASM **慢 6.3–6.9 倍**，而且每帧都在分配。

### 为什么编译成 WASM，而不是用原生库

一份二进制，所有平台。同一个 13.8 KB 模块跑在 Android WebView、桌面浏览器和 iOS 上 —— 不需要按架构分别构建 NDK、不需要 JNI 桥、不需要平台特定内存模型。代价是一个受沙箱约束的内存空间，而这正是设计想要的：内核独占连续缓冲区，JS 通过视图读取。

### 为什么出两份 WASM

标量版在任何支持 WebAssembly 的环境都能跑。SIMD128 版把浮点运算按 4 通道向量化。应用启动时用 `WebAssembly.validate` 探测，加载设备支持的那一份 —— 新硬件走更快的路径，旧硬件照样能用。

---

## 渲染：自己写的后处理管线

没有用 three.js 的 `UnrealBloomPass`（多 pass、多 RenderTarget，移动端太重）。换成单 HDR Target + Dual-Kawase 四层 mip：

```text
主场景 (HalfFloat RT, MSAA×2)
   │  alpha 通道做标记：场景 = 1.0，照片 = 0.0
   ├─> bright pass       只提发光区
   ├─> Kawase 降采样 ×4
   ├─> Kawase 升采样 ×4
   └─> composite         按 alpha 混合 ACES 色调与照片真彩
                          单次输出到屏幕
```

关键设计：**照片走 alpha = 0 的直出通道**，不参与 ACES 色调映射。所以挂上去的照片保持原本的颜色，而树本身有电影感的暖调，两者互不干扰，也不会互相过曝。

## 照片

导入的照片会在应用私有 IndexedDB 里保存原图，重新打开应用还在。

三档清晰度可实时切换并重传纹理：

| 档位 | 上限边长 | 适用 |
|---|---:|---|
| 原图 | 4096 | 少张照片，最高画质（4K 无二次降质 + 锐化） |
| 高清 | 2048 | 兼顾清晰与显存 |
| 流畅 | 1024 | 多张照片省内存 |

每一档带独立的锐化强度、mip bias 与各向异性过滤参数。

## 手势控制

MediaPipe HandLandmarker，GPU delegate，模型随包内置：

| 手势 | 判定 | 动作 |
|---|---|---|
| 张开手掌 | 指尖伸展比 > 1.7 | 散开，并跟随手掌位置旋转 |
| 握拳 | 伸展比 < 1.5 | 收束回树形 |
| 拇指食指捏合 | 指间距比 < 0.35（退出阈值 0.52） | 聚焦照片 |

捏合用进入 / 退出双阈值，避免识别结果在边界抖动导致画面闪烁。

手势只有主动点「开启手势」才会申请摄像头权限，不开启完全不影响触控与按钮。

## 完全离线

应用内**没有任何远程请求**：three.js、MediaPipe、手势模型、WASM 内核全部打包进 APK。断网状态下功能完整。

状态面板的两个图标没有引入任何图标字体库，直接用 CSS `::before` 生成符号（`content: "◉"` / `"●"`），因此不存在字体表请求。

## 架构

```text
src/
├── app/index.html          # 单文件应用：HTML + CSS + GLSL + ES Module
│                           #   Three.js 场景 / 后处理管线 / WASM 内存桥
│                           #   MediaPipe 手势 / IndexedDB 相册 / 移动端面板
├── kernel/kernel.c         # ← 核心：C/WASM 仿真内核（Sim + PointSim + SnowSim）
└── kernel-rust/            # 同一套内核的 Rust 写法，用于语言对比
    ├── lib.rs
    └── Cargo.toml

vendor/
├── particle-kernel.wasm.b64        # 预编译内核：标量版（base64）
└── particle-kernel-simd.wasm.b64   # 预编译内核：SIMD128 版（base64）

scripts/
├── decode-wasm.py          # 内核 base64 → 二进制
├── decode-images.py        # 展示图 base64 → 图片
├── build-kernel.sh         # zig cc → 两套 wasm，并同步 base64 副本
├── test-kernel.mjs         # 矩阵语义 / 颜色 / 隐藏态回归
├── test-kernel-scale.mjs   # 全规模槽位边界与位置收敛
├── bench.mjs               # JS vs WASM 标量 vs SIMD 基准
├── test-all.sh  /  bench.sh
└── repack.py               # APK 重打包（替换 web 资源）

android/                    # Capacitor 工程配置
```

## 快速开始

### 1. 准备外部资源

体积原因，以下四项外部资源不纳入版本控制，首次自行准备：

| 资源 | 来源 | 放到 |
|---|---|---|
| three.js r160 | `npm i three@0.160.0`，取 `build/three.module.js` | `src/app/vendor/` |
| three.js addons | 同包 `examples/jsm/` 下的 `environments/RoomEnvironment.js` | `src/app/vendor/three-addons/` |
| MediaPipe Tasks Vision | `npm i @mediapipe/tasks-vision@0.10.3`，取 `wasm/` 整目录 | `src/app/vendor/mediapipe/` |
| 手部关键点模型 | MediaPipe 官方 `hand_landmarker.task` | `src/app/models/` |

预编译内核以 **base64 文本** 形式放在 `vendor/`（纯文本通道也能分发二进制）。先还原成真正的 wasm：

```bash
python scripts/decode-wasm.py    # vendor/*.wasm.b64 → vendor/*.wasm
```

也可以直接编译（见下一步），`build-kernel.sh` 会自动同步 base64 副本。

### 2. 跑网页版

```bash
cd src/app
python -m http.server 8080
# 打开 http://localhost:8080/index.html
```

> 摄像头手势需要安全上下文。`localhost` 与 `127.0.0.1` 在 Chrome 下都算安全源，用局域网 IP 则需 HTTPS。

### 3. 重建内核

```bash
# 需要 zig 0.13.x：https://ziglang.org/download/
ZIG=/path/to/zig bash scripts/build-kernel.sh
```

产物写入 `vendor/`，标量版与 SIMD128 版各一份。

### 4. 测试与基准

```bash
bash scripts/test-all.sh     # 正确性回归，两套 wasm 都跑
bash scripts/bench.sh        # 性能基准，需 three.js，脚本内有两种提供方式
```

### 5. 打包 APK

```bash
cd android
npm install
npm run sync          # 把 src/app 同步到 Capacitor 的 webDir
npx cap add android   # 首次
npx cap sync android
cd android && ./gradlew assembleRelease
```

## 下载

**直接下载安装，不用编译：**

| 版本 | 大小 | 下载 |
|---|---:|---|
| Android APK（通用） | 12.4 MB | **[⬇ 下载 particle-christmas-tree.apk](https://github.com/xia3179679755-ui/particle-christmas-tree/releases/latest/download/particle-christmas-tree.apk)** |

校验：

```
SHA-256  72f0f878b282d954da6ca6113705ebef595ff2ea1231ad12fc198ae5999a258a
```

全部版本见 [Releases](https://github.com/xia3179679755-ui/particle-christmas-tree/releases)。

| 项 | 值 |
|---|---|
| 包名 | `com.codex.particlechristmastree` |
| 版本 | 1.0 |
| 最低版本 | Android 7.0（API 24） |
| 权限 | 摄像头（仅开启手势时申请）、网络 |
| 存储 | 不申请公共存储，照片存应用私有 IndexedDB |

> 首次安装需为文件管理器或浏览器允许一次「安装未知应用」。
> 旧版覆盖安装若报签名冲突，先卸载旧版（会清空照片）。
| 关闭视锥剔除 | InstancedMesh 包围盒无法描述动画位置，主动关闭省掉无用判定 |
| 确定性随机 | 雪花用 xorshift32 而非 `Math.random()`，避免跨帧抖动 |

运行时观察（按 `S` 打开状态面板，或控制台）：

```js
window.__particleKernel   // { ready, simd, frames, lastVisible, fallback }
```

## 已知限制

- WebView 里 `detectForVideo` 是同步调用，手势识别与渲染争抢主线程，已用帧预算保护（默认 24 fps 检测）
- 照片存 IndexedDB，卸载应用会清空
- 内核不可用时自动回落到纯 JS 路径，画面与功能一致，性能略降
- 弱光或逆光下手势识别率会下降；背景杂乱时握拳与张掌可能误判

## 参与

Issue 与 PR 都欢迎。改内核逻辑后请先跑 `bash scripts/test-all.sh`——它会逐元素比对矩阵与 three.js 的语义，防止出现肉眼难察觉的偏移。

## License

MIT — 见 [LICENSE](LICENSE)。© 2026 Lily Sterling

第三方组件：three.js（MIT）、MediaPipe Tasks Vision（Apache-2.0）、Capacitor（MIT）。