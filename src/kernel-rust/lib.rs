//! 粒子仿真内核：把粒子位置的插值、旋转积分、缩放插值，以及
//! 版权：Copyright (c) 2026 Lily Sterling（MIT License）
//! InstancedMesh 需要的 4x4 矩阵合成，全部搬到 Rust/WASM 里算。
//!
//! JS 侧零拷贝：每个字段都是一段独立的连续缓冲区，JS 用 TypedArray
//! 视图直接读写；每帧只需一次 sim_update 调用，再按批次做几次
//! instanceMatrix.array.set() 的 memcpy。
//!
//! 矩阵合成严格对齐 three.js 的 Matrix4.compose(position, quaternion, scale)
//! 与 Euler(order='XYZ') 的约定，保证画面与原来逐像素一致。

struct Sim {
    n: usize,
    /// 当前位置 xyz 连续存放（3n）
    pos: Vec<f32>,
    /// 树形态目标位置（3n）
    pos_tree: Vec<f32>,
    /// 散开形态目标位置（3n）
    pos_scatter: Vec<f32>,
    /// 欧拉角 XYZ（3n）
    rot: Vec<f32>,
    /// 散开状态下的自转角速度（3n）
    spin: Vec<f32>,
    /// 基础缩放（n）
    base: Vec<f32>,
    /// 当前缩放，逐帧插值（n）
    cur: Vec<f32>,
    /// 灰尘呼吸相位（n）
    phase: Vec<f32>,
    /// 标志位：active、is_dust，交错存放（2n）
    flags: Vec<u8>,
    /// 该粒子输出矩阵在 out 里的起始下标（f32 下标，n）
    slot: Vec<u32>,
    /// 输出矩阵池，每个粒子固定 16 个 f32
    out: Vec<f32>,
}

const MODE_TREE: u32 = 0;
const MODE_SCATTER: u32 = 1;
const MODE_FOCUS: u32 = 2;

/// 按 three.js Matrix4.compose + Euler(XYZ) 的约定合成列主序矩阵
#[inline(always)]
fn compose(
    out: &mut [f32],
    px: f32, py: f32, pz: f32,
    ex: f32, ey: f32, ez: f32,
    s: f32,
) {
    let c1 = (ex * 0.5).cos();
    let c2 = (ey * 0.5).cos();
    let c3 = (ez * 0.5).cos();
    let s1 = (ex * 0.5).sin();
    let s2 = (ey * 0.5).sin();
    let s3 = (ez * 0.5).sin();

    let qx = s1 * c2 * c3 + c1 * s2 * s3;
    let qy = c1 * s2 * c3 - s1 * c2 * s3;
    let qz = c1 * c2 * s3 + s1 * s2 * c3;
    let qw = c1 * c2 * c3 - s1 * s2 * s3;

    let x2 = qx + qx;
    let y2 = qy + qy;
    let z2 = qz + qz;
    let xx = qx * x2;
    let xy = qx * y2;
    let xz = qx * z2;
    let yy = qy * y2;
    let yz = qy * z2;
    let zz = qz * z2;
    let wx = qw * x2;
    let wy = qw * y2;
    let wz = qw * z2;

    out[0] = (1.0 - (yy + zz)) * s;
    out[1] = (xy + wz) * s;
    out[2] = (xz - wy) * s;
    out[3] = 0.0;
    out[4] = (xy - wz) * s;
    out[5] = (1.0 - (xx + zz)) * s;
    out[6] = (yz + wx) * s;
    out[7] = 0.0;
    out[8] = (xz + wy) * s;
    out[9] = (yz - wx) * s;
    out[10] = (1.0 - (xx + yy)) * s;
    out[11] = 0.0;
    out[12] = px;
    out[13] = py;
    out[14] = pz;
    out[15] = 1.0;
}

/// 新建仿真实例。out_floats 是输出矩阵池长度（f32 个数）。
#[no_mangle]
pub extern "C" fn sim_new(n: usize, out_floats: usize) -> *mut Sim {
    let mut sim = Box::new(Sim {
        n,
        pos: vec![0.0; n * 3],
        pos_tree: vec![0.0; n * 3],
        pos_scatter: vec![0.0; n * 3],
        rot: vec![0.0; n * 3],
        spin: vec![0.0; n * 3],
        base: vec![1.0; n],
        cur: vec![1.0; n],
        phase: vec![0.0; n],
        flags: vec![0; n * 2],
        slot: vec![u32::MAX; n],
        out: vec![0.0; out_floats.max(n * 16)],
    });
    for s in sim.out.iter_mut() {
        *s = 0.0;
    }
    Box::into_raw(sim)
}

#[no_mangle]
pub unsafe extern "C" fn sim_free(sim: *mut Sim) {
    if !sim.is_null() {
        drop(Box::from_raw(sim));
    }
}

#[no_mangle]
pub unsafe extern "C" fn sim_ptr_pos(sim: *mut Sim) -> *mut f32 { (*sim).pos.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_tree(sim: *mut Sim) -> *mut f32 { (*sim).pos_tree.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_scatter(sim: *mut Sim) -> *mut f32 { (*sim).pos_scatter.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_rot(sim: *mut Sim) -> *mut f32 { (*sim).rot.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_spin(sim: *mut Sim) -> *mut f32 { (*sim).spin.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_base(sim: *mut Sim) -> *mut f32 { (*sim).base.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_cur(sim: *mut Sim) -> *mut f32 { (*sim).cur.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_phase(sim: *mut Sim) -> *mut f32 { (*sim).phase.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_flags(sim: *mut Sim) -> *mut u8 { (*sim).flags.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_slot(sim: *mut Sim) -> *mut u32 { (*sim).slot.as_mut_ptr() }
#[no_mangle]
pub unsafe extern "C" fn sim_ptr_out(sim: *mut Sim) -> *mut f32 { (*sim).out.as_mut_ptr() }

/// 读取单粒子的当前位置，供射线拾取使用。
#[no_mangle]
pub unsafe extern "C" fn sim_get_position(sim: *const Sim, i: usize) -> f32 {
    let s = &*sim;
    if i < s.n { s.pos[i * 3] } else { 0.0 }
}

/// 每帧调用一次：位置插值、旋转积分、缩放插值，并写入 4x4 矩阵。
/// 返回本帧实际可见的粒子数。
#[no_mangle]
pub unsafe extern "C" fn sim_update(sim: *mut Sim, dt: f32, mode: u32, elapsed: f32) -> u32 {
    let s = &mut *sim;
    let lerp_pos = if 2.0 * dt < 1.0 { 2.0 * dt } else { 1.0 };
    let lerp_scale = if 4.0 * dt < 1.0 { 4.0 * dt } else { 1.0 };
    let mut visible = 0u32;

    for i in 0..s.n {
        let o = s.slot[i] as usize;
        if o == u32::MAX as usize || o + 16 > s.out.len() {
            continue;
        }
        let active = s.flags[i * 2] != 0;
        let dust = s.flags[i * 2 + 1] != 0;

        // 未激活，或聚合模式下本就看不见的灰尘：写零矩阵占位
        if !active || (dust && mode == MODE_TREE) {
            for k in 0..16 {
                s.out[o + k] = 0.0;
            }
            continue;
        }
        visible += 1;

        let i3 = i * 3;
        let (tx, ty, tz) = if mode == MODE_SCATTER || mode == MODE_FOCUS {
            (s.pos_scatter[i3], s.pos_scatter[i3 + 1], s.pos_scatter[i3 + 2])
        } else {
            (s.pos_tree[i3], s.pos_tree[i3 + 1], s.pos_tree[i3 + 2])
        };

        let px = s.pos[i3] + (tx - s.pos[i3]) * lerp_pos;
        let py = s.pos[i3 + 1] + (ty - s.pos[i3 + 1]) * lerp_pos;
        let pz = s.pos[i3 + 2] + (tz - s.pos[i3 + 2]) * lerp_pos;
        s.pos[i3] = px;
        s.pos[i3 + 1] = py;
        s.pos[i3 + 2] = pz;

        if mode == MODE_SCATTER {
            s.rot[i3] += s.spin[i3] * dt;
            s.rot[i3 + 1] += s.spin[i3 + 1] * dt;
            s.rot[i3 + 2] += s.spin[i3 + 2] * dt;
        } else if mode == MODE_TREE {
            s.rot[i3] += (0.0 - s.rot[i3]) * dt;
            s.rot[i3 + 2] += (0.0 - s.rot[i3 + 2]) * dt;
            s.rot[i3 + 1] += 0.5 * dt;
        }

        let mut target_scale = s.base[i];
        if dust {
            target_scale = s.base[i] * (0.8 + 0.4 * (elapsed * 4.0 + s.phase[i]).sin());
        } else if mode == MODE_FOCUS {
            target_scale = s.base[i] * 0.8;
        }
        let cur = s.cur[i] + (target_scale - s.cur[i]) * lerp_scale;
        s.cur[i] = cur;

        compose(&mut s.out[o..o + 16], px, py, pz, s.rot[i3], s.rot[i3 + 1], s.rot[i3 + 2], cur);
    }

    visible
}
