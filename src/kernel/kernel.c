/*
 * 粒子仿真与特效内核 · C 版（freestanding，零 libc，编译到 wasm32）
 *
 * 管辖四大子系统，全部运行在同一块线性内存内，零 GC 压力：
 *   1. Sim      ：树饰品 InstancedMesh（1500+ 实例）位置/旋转/缩放阻尼插值、
 *                 4x4 列主序矩阵合成与逐实例微闪着色
 *   2. PointSim ：星尘萤火（2000）+ 树身螺旋暖光灯串（360）+ 远景星空（240）
 *                 驱动 GPU Soft-Bokeh Point Shader（相比 3D 四面体减少 75% 传输）
 *   3. SnowSim  ：1000 枚雪花在 WASM 内用 xorshift32 确定性伪随机 + fsin 飘落更新
 *
 * 版权：Copyright (c) 2026 Lily Sterling（MIT License）
 *
 * 语言统计说明：本文件是仓库唯一的 C 源文件，由 linguist 按真实字节数计入统计。
 */

typedef unsigned char u8;
typedef unsigned int u32;
typedef float f32;

#define EXPORT(name) __attribute__((export_name(#name)))
#define SLOT_UNASSIGNED 0xFFFFFFFFu

#define MODE_TREE    0u
#define MODE_SCATTER 1u
#define MODE_FOCUS   2u

#define PKIND_DUST    0u
#define PKIND_GARLAND 1u
#define PKIND_STAR    2u

/* ---------- 内存分配（bump allocator） ---------- */

extern unsigned char __heap_base;
static u32 g_bump = 0;

static void *balloc(u32 bytes) {
    if (bytes == 0) bytes = 8u;
    u32 aligned = (bytes + 7u) & ~7u;
    if (aligned < bytes) return 0;
    if (g_bump == 0) g_bump = ((u32)(unsigned long)&__heap_base + 7u) & ~7u;
    u32 need = g_bump + aligned;
    if (need < g_bump) return 0;
    u32 have = __builtin_wasm_memory_size(0) * 65536u;
    if (need > have) {
        u32 pages = (need - have + 65535u) / 65536u;
        if (__builtin_wasm_memory_grow(0, pages) == (u32)-1) return 0;
    }
    void *p = (void *)(unsigned long)g_bump;
    g_bump = need;
    return p;
}

/* ---------- 快速数学工具（零 libm） ---------- */

static inline f32 fsin(f32 x) {
    const f32 TAU = 6.283185307179586f;
    const f32 PI = 3.141592653589793f;
    const f32 PIO2 = 1.5707963267948966f;
    f32 k = __builtin_floorf(x * 0.15915494309189535f + 0.5f);
    x -= k * TAU;
    if (x > PIO2) x = PI - x;
    else if (x < -PIO2) x = -PI - x;
    f32 x2 = x * x;
    return x * (1.0f + x2 * (-0.16666667f + x2 * (0.0083333310f
             + x2 * (-0.00019840874f + x2 * 2.7525562e-6f))));
}

static inline f32 fcos(f32 x) { return fsin(x + 1.5707963267948966f); }

/* 帧率无关阻尼因子：近似 1 - exp(-rate * dt)，使 30/60/120fps 手感一致 */
static inline f32 damp_factor(f32 rate, f32 dt) {
    f32 x = rate * dt;
    if (x <= 0.0f) return 0.0f;
    if (x >= 6.0f) return 1.0f;
    f32 x2 = x * x;
    f32 num = x + 0.5f * x2 + 0.16666667f * x2 * x;
    return num / (1.0f + num);
}

static inline f32 clampf(f32 v, f32 lo, f32 hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline f32 frand01(u32 *state) {
    u32 x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (f32)(x & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

/* ---------- 1. InstancedMesh 粒子内核（Sim） ---------- */

typedef struct {
    u32 n;
    u32 active_n;
    u32 out_floats;
    f32 *pos;         /* 3n 当前位置 */
    f32 *pos_tree;    /* 3n 树形态目标 */
    f32 *pos_scatter; /* 3n 散开目标 */
    f32 *rot;         /* 3n 欧拉角 XYZ */
    f32 *spin;        /* 3n 自转角速度 */
    f32 *base;        /* n  基础缩放 */
    f32 *cur;         /* n  当前缩放 */
    f32 *phase;       /* n  闪烁相位 */
    f32 *tint;        /* n  色相偏移 0..1 */
    u8  *flags;       /* 2n active / is_dust */
    u32 *slot;        /* n  矩阵在 out 里的 f32 起始下标（未分配为 SLOT_UNASSIGNED） */
    f32 *out;         /* 矩阵池 */
    f32 *color;       /* 颜色池：与矩阵池同序 */
} Sim;

EXPORT(sim_new)
Sim *sim_new(u32 n, u32 out_floats) {
    if (n == 0 || out_floats < 16) return 0;
    Sim *s = (Sim *)balloc(sizeof(Sim));
    if (!s) return 0;
    s->n = n;
    s->active_n = n;
    s->out_floats = out_floats;

    s->pos         = (f32 *)balloc(n * 3u * 4u);
    s->pos_tree    = (f32 *)balloc(n * 3u * 4u);
    s->pos_scatter = (f32 *)balloc(n * 3u * 4u);
    s->rot         = (f32 *)balloc(n * 3u * 4u);
    s->spin        = (f32 *)balloc(n * 3u * 4u);
    s->base        = (f32 *)balloc(n * 4u);
    s->cur         = (f32 *)balloc(n * 4u);
    s->phase       = (f32 *)balloc(n * 4u);
    s->tint        = (f32 *)balloc(n * 4u);
    s->flags       = (u8  *)balloc(n * 2u);
    s->slot        = (u32 *)balloc(n * 4u);
    s->out         = (f32 *)balloc(out_floats * 4u);
    s->color       = (f32 *)balloc((out_floats / 16u) * 3u * 4u);

    if (!s->pos || !s->pos_tree || !s->pos_scatter || !s->rot || !s->spin ||
        !s->base || !s->cur || !s->phase || !s->tint || !s->flags ||
        !s->slot || !s->out || !s->color) {
        return 0;
    }

    for (u32 i = 0; i < n * 3u; i++) {
        s->pos[i] = 0.0f; s->pos_tree[i] = 0.0f; s->pos_scatter[i] = 0.0f;
        s->rot[i] = 0.0f; s->spin[i] = 0.0f;
    }
    for (u32 i = 0; i < n; i++) {
        s->base[i] = 1.0f;
        s->cur[i] = 1.0f;
        s->phase[i] = 0.0f;
        s->tint[i] = 0.5f;
        s->flags[i * 2u] = 0;
        s->flags[i * 2u + 1u] = 0;
        s->slot[i] = SLOT_UNASSIGNED;
    }
    for (u32 i = 0; i < out_floats; i++) s->out[i] = 0.0f;
    for (u32 i = 0; i < (out_floats / 16u) * 3u; i++) s->color[i] = 1.0f;
    return s;
}

EXPORT(sim_set_active_count)
void sim_set_active_count(Sim *s, u32 count) {
    if (!s) return;
    s->active_n = (count <= s->n) ? count : s->n;
}

EXPORT(sim_ptr_pos)     f32 *sim_ptr_pos(Sim *s)     { return s ? s->pos : 0; }
EXPORT(sim_ptr_tree)    f32 *sim_ptr_tree(Sim *s)    { return s ? s->pos_tree : 0; }
EXPORT(sim_ptr_scatter) f32 *sim_ptr_scatter(Sim *s) { return s ? s->pos_scatter : 0; }
EXPORT(sim_ptr_rot)     f32 *sim_ptr_rot(Sim *s)     { return s ? s->rot : 0; }
EXPORT(sim_ptr_spin)    f32 *sim_ptr_spin(Sim *s)    { return s ? s->spin : 0; }
EXPORT(sim_ptr_base)    f32 *sim_ptr_base(Sim *s)    { return s ? s->base : 0; }
EXPORT(sim_ptr_cur)     f32 *sim_ptr_cur(Sim *s)     { return s ? s->cur : 0; }
EXPORT(sim_ptr_phase)   f32 *sim_ptr_phase(Sim *s)   { return s ? s->phase : 0; }
EXPORT(sim_ptr_tint)    f32 *sim_ptr_tint(Sim *s)    { return s ? s->tint : 0; }
EXPORT(sim_ptr_flags)   u8  *sim_ptr_flags(Sim *s)   { return s ? s->flags : 0; }
EXPORT(sim_ptr_slot)    u32 *sim_ptr_slot(Sim *s)    { return s ? s->slot : 0; }
EXPORT(sim_ptr_out)     f32 *sim_ptr_out(Sim *s)     { return s ? s->out : 0; }
EXPORT(sim_ptr_color)   f32 *sim_ptr_color(Sim *s)   { return s ? s->color : 0; }

/* 严格对齐 three.js Matrix4.compose(position, quaternion, scale) + Euler(XYZ) */
static inline void compose(f32 *m,
                           f32 px, f32 py, f32 pz,
                           f32 ex, f32 ey, f32 ez,
                           f32 s) {
    f32 c1 = fcos(ex * 0.5f), c2 = fcos(ey * 0.5f), c3 = fcos(ez * 0.5f);
    f32 s1 = fsin(ex * 0.5f), s2 = fsin(ey * 0.5f), s3 = fsin(ez * 0.5f);

    f32 qx = s1 * c2 * c3 + c1 * s2 * s3;
    f32 qy = c1 * s2 * c3 - s1 * c2 * s3;
    f32 qz = c1 * c2 * s3 + s1 * s2 * c3;
    f32 qw = c1 * c2 * c3 - s1 * s2 * s3;

    f32 x2 = qx + qx, y2 = qy + qy, z2 = qz + qz;
    f32 xx = qx * x2, xy = qx * y2, xz = qx * z2;
    f32 yy = qy * y2, yz = qy * z2, zz = qz * z2;
    f32 wx = qw * x2, wy = qw * y2, wz = qw * z2;

    m[0]  = (1.0f - (yy + zz)) * s;
    m[1]  = (xy + wz) * s;
    m[2]  = (xz - wy) * s;
    m[3]  = 0.0f;
    m[4]  = (xy - wz) * s;
    m[5]  = (1.0f - (xx + zz)) * s;
    m[6]  = (yz + wx) * s;
    m[7]  = 0.0f;
    m[8]  = (xz + wy) * s;
    m[9]  = (yz - wx) * s;
    m[10] = (1.0f - (xx + yy)) * s;
    m[11] = 0.0f;
    m[12] = px;
    m[13] = py;
    m[14] = pz;
    m[15] = 1.0f;
}

EXPORT(sim_update)
u32 sim_update(Sim *s, f32 dt, u32 mode, f32 elapsed) {
    if (!s) return 0;
    f32 lerp_pos = damp_factor(2.3f, dt);
    f32 lerp_scale = damp_factor(4.5f, dt);
    f32 lerp_rot = damp_factor(1.4f, dt);
    u32 visible = 0;
    u32 count = s->active_n;

    for (u32 i = 0; i < count; i++) {
        u32 o = s->slot[i];
        /* 未绑定槽位直接跳过，绝不会误写 out[0] */
        if (o == SLOT_UNASSIGNED || o + 16u > s->out_floats) continue;

        u32 c3 = (o >> 4) * 3u;
        u32 i3 = i * 3u;
        u32 active = s->flags[i * 2u];
        u32 dust = s->flags[i * 2u + 1u];

        if (!active || (dust && mode == MODE_TREE)) {
            for (u32 k = 0; k < 16u; k++) s->out[o + k] = 0.0f;
            s->color[c3] = 0.0f;
            s->color[c3 + 1u] = 0.0f;
            s->color[c3 + 2u] = 0.0f;
            continue;
        }
        visible++;

        const f32 *tgt = (mode == MODE_SCATTER || mode == MODE_FOCUS)
                         ? s->pos_scatter : s->pos_tree;
        f32 px = s->pos[i3]      + (tgt[i3]      - s->pos[i3])      * lerp_pos;
        f32 py = s->pos[i3 + 1u] + (tgt[i3 + 1u] - s->pos[i3 + 1u]) * lerp_pos;
        f32 pz = s->pos[i3 + 2u] + (tgt[i3 + 2u] - s->pos[i3 + 2u]) * lerp_pos;
        s->pos[i3] = px; s->pos[i3 + 1u] = py; s->pos[i3 + 2u] = pz;

        if (mode == MODE_SCATTER) {
            s->rot[i3]      += s->spin[i3]      * dt;
            s->rot[i3 + 1u] += s->spin[i3 + 1u] * dt;
            s->rot[i3 + 2u] += s->spin[i3 + 2u] * dt;
        } else if (mode == MODE_TREE) {
            s->rot[i3]      += (0.0f - s->rot[i3])      * lerp_rot;
            s->rot[i3 + 2u] += (0.0f - s->rot[i3 + 2u]) * lerp_rot;
            s->rot[i3 + 1u] += 0.45f * dt;
        }

        f32 ph = s->phase[i];
        f32 scale = s->base[i];
        f32 glow = 1.0f;
        f32 bob_y = 0.0f;

        if (dust) {
            f32 breathe = 0.8f + 0.4f * fsin(elapsed * 4.0f + ph);
            scale = s->base[i] * breathe;
            glow = 0.76f + 0.28f * breathe;
        } else if (mode == MODE_FOCUS) {
            scale = s->base[i] * 0.78f;
            glow = 0.90f;
        } else {
            /* 树饰品极轻微的悬浮呼吸与微闪 */
            bob_y = 0.045f * fsin(elapsed * 1.25f + ph);
        }

        /* 双频错相珠宝微闪：既细腻又有金属高光瞬态，且严格控制上限防止 Bloom 糊成白团 */
        f32 w1 = fsin(elapsed * 1.85f + ph * 1.37f);
        f32 w2 = fsin(elapsed * 4.70f + ph * 2.91f);
        f32 twinkle = 0.96f + 0.055f * w1 + 0.025f * w2;
        if (mode == MODE_SCATTER) {
            f32 d2 = px * px + py * py + pz * pz;
            f32 spread = d2 > 1.0f ? (d2 < 900.0f ? d2 * (1.0f / 900.0f) : 1.0f) : 0.0f;
            twinkle *= 1.0f + 0.14f * spread;
        }

        f32 cur = s->cur[i] + (scale - s->cur[i]) * lerp_scale;
        s->cur[i] = cur;

        /* 逐实例细微冷暖分化（绕 1.0 微调） */
        f32 micro = fsin(ph * 3.13f) * 0.05f;
        f32 warm = (s->tint[i] - 0.5f) * 2.0f + micro;
        f32 r = clampf((1.0f + warm * 0.10f) * twinkle * glow, 0.0f, 1.26f);
        f32 g = clampf((1.0f - warm * 0.03f) * twinkle * glow, 0.0f, 1.26f);
        f32 b = clampf((1.0f - warm * 0.14f) * twinkle * glow, 0.0f, 1.26f);
        s->color[c3] = r; s->color[c3 + 1u] = g; s->color[c3 + 2u] = b;

        compose(s->out + o, px, py + bob_y, pz,
                s->rot[i3], s->rot[i3 + 1u], s->rot[i3 + 2u], cur);
    }
    return visible;
}

EXPORT(sim_get_x) f32 sim_get_x(Sim *s, u32 i) { return (s && i < s->n) ? s->pos[i * 3u] : 0.0f; }
EXPORT(sim_get_y) f32 sim_get_y(Sim *s, u32 i) { return (s && i < s->n) ? s->pos[i * 3u + 1u] : 0.0f; }
EXPORT(sim_get_z) f32 sim_get_z(Sim *s, u32 i) { return (s && i < s->n) ? s->pos[i * 3u + 2u] : 0.0f; }

/* ---------- 2. GPU Bokeh 点精灵内核（PointSim：星尘 + 螺旋灯串 + 远景星空） ---------- */

typedef struct {
    u32 n;
    f32 *pos;
    f32 *pos_tree;
    f32 *pos_scatter;
    f32 *phase;
    f32 *base_size;
    f32 *tint;
    u8  *kind;      /* PKIND_DUST | PKIND_GARLAND | PKIND_STAR */
    u8  *active;
    f32 *out_pos;   /* 3n */
    f32 *out_size;  /* n  */
    f32 *out_color; /* 3n */
} PointSim;

EXPORT(psim_new)
PointSim *psim_new(u32 n) {
    if (n == 0) return 0;
    PointSim *ps = (PointSim *)balloc(sizeof(PointSim));
    if (!ps) return 0;
    ps->n = n;
    ps->pos         = (f32 *)balloc(n * 3u * 4u);
    ps->pos_tree    = (f32 *)balloc(n * 3u * 4u);
    ps->pos_scatter = (f32 *)balloc(n * 3u * 4u);
    ps->phase       = (f32 *)balloc(n * 4u);
    ps->base_size   = (f32 *)balloc(n * 4u);
    ps->tint        = (f32 *)balloc(n * 4u);
    ps->kind        = (u8  *)balloc(n);
    ps->active      = (u8  *)balloc(n);
    ps->out_pos     = (f32 *)balloc(n * 3u * 4u);
    ps->out_size    = (f32 *)balloc(n * 4u);
    ps->out_color   = (f32 *)balloc(n * 3u * 4u);

    if (!ps->pos || !ps->pos_tree || !ps->pos_scatter || !ps->phase ||
        !ps->base_size || !ps->tint || !ps->kind || !ps->active ||
        !ps->out_pos || !ps->out_size || !ps->out_color) {
        return 0;
    }

    for (u32 i = 0; i < n * 3u; i++) {
        ps->pos[i] = 0.0f; ps->pos_tree[i] = 0.0f; ps->pos_scatter[i] = 0.0f;
        ps->out_pos[i] = 0.0f; ps->out_color[i] = 1.0f;
    }
    for (u32 i = 0; i < n; i++) {
        ps->phase[i] = 0.0f;
        ps->base_size[i] = 1.0f;
        ps->tint[i] = 0.5f;
        ps->kind[i] = PKIND_DUST;
        ps->active[i] = 0;
        ps->out_size[i] = 0.0f;
    }
    return ps;
}

EXPORT(psim_ptr_pos)       f32 *psim_ptr_pos(PointSim *ps)       { return ps ? ps->pos : 0; }
EXPORT(psim_ptr_tree)      f32 *psim_ptr_tree(PointSim *ps)      { return ps ? ps->pos_tree : 0; }
EXPORT(psim_ptr_scatter)   f32 *psim_ptr_scatter(PointSim *ps)   { return ps ? ps->pos_scatter : 0; }
EXPORT(psim_ptr_phase)     f32 *psim_ptr_phase(PointSim *ps)     { return ps ? ps->phase : 0; }
EXPORT(psim_ptr_base_size) f32 *psim_ptr_base_size(PointSim *ps) { return ps ? ps->base_size : 0; }
EXPORT(psim_ptr_tint)      f32 *psim_ptr_tint(PointSim *ps)      { return ps ? ps->tint : 0; }
EXPORT(psim_ptr_kind)      u8  *psim_ptr_kind(PointSim *ps)      { return ps ? ps->kind : 0; }
EXPORT(psim_ptr_active)    u8  *psim_ptr_active(PointSim *ps)    { return ps ? ps->active : 0; }
EXPORT(psim_ptr_out_pos)   f32 *psim_ptr_out_pos(PointSim *ps)   { return ps ? ps->out_pos : 0; }
EXPORT(psim_ptr_out_size)  f32 *psim_ptr_out_size(PointSim *ps)  { return ps ? ps->out_size : 0; }
EXPORT(psim_ptr_out_color) f32 *psim_ptr_out_color(PointSim *ps) { return ps ? ps->out_color : 0; }

EXPORT(psim_update)
u32 psim_update(PointSim *ps, f32 dt, u32 mode, f32 elapsed) {
    if (!ps) return 0;
    f32 lerp_pos = damp_factor(2.4f, dt);
    u32 visible = 0;

    for (u32 i = 0; i < ps->n; i++) {
        u32 i3 = i * 3u;
        if (!ps->active[i]) {
            ps->out_size[i] = 0.0f;
            continue;
        }
        u32 k = ps->kind[i];
        f32 ph = ps->phase[i];

        if (k == PKIND_DUST) {
            if (mode == MODE_TREE) {
                /* 聚合态保留约 12% 极轻柔的环树星火，其余隐去以免喧宾夺主 */
                if ((i & 7u) != 0u) {
                    ps->out_size[i] = 0.0f;
                    continue;
                }
            }
            const f32 *tgt = (mode == MODE_TREE) ? ps->pos_tree : ps->pos_scatter;
            f32 px = ps->pos[i3]      + (tgt[i3]      - ps->pos[i3])      * lerp_pos;
            f32 py = ps->pos[i3 + 1u] + (tgt[i3 + 1u] - ps->pos[i3 + 1u]) * lerp_pos;
            f32 pz = ps->pos[i3 + 2u] + (tgt[i3 + 2u] - ps->pos[i3 + 2u]) * lerp_pos;
            ps->pos[i3] = px; ps->pos[i3 + 1u] = py; ps->pos[i3 + 2u] = pz;

            f32 drift = (mode == MODE_TREE) ? 0.14f : 0.35f;
            ps->out_pos[i3]      = px + fcos(elapsed * 0.7f + ph) * drift;
            ps->out_pos[i3 + 1u] = py + fsin(elapsed * 0.9f + ph * 1.3f) * drift;
            ps->out_pos[i3 + 2u] = pz + fsin(elapsed * 0.6f + ph * 0.7f) * drift;

            f32 pulse = 0.65f + 0.35f * fsin(elapsed * 3.1f + ph);
            f32 dim = (mode == MODE_TREE) ? 0.55f : ((mode == MODE_FOCUS) ? 0.75f : 1.0f);
            ps->out_size[i] = ps->base_size[i] * (0.75f + 0.45f * pulse) * ((mode == MODE_TREE) ? 0.75f : 1.0f);

            /* 金色暖光与冰蓝星点交错 */
            f32 ice = ps->tint[i];
            f32 r = (1.05f - ice * 0.45f) * pulse * dim;
            f32 g = (0.86f + ice * 0.04f) * pulse * dim;
            f32 b = (0.52f + ice * 0.58f) * pulse * dim;
            ps->out_color[i3] = r; ps->out_color[i3 + 1u] = g; ps->out_color[i3 + 2u] = b;
            visible++;
        } else if (k == PKIND_GARLAND) {
            const f32 *tgt = (mode == MODE_TREE) ? ps->pos_tree : ps->pos_scatter;
            f32 px = ps->pos[i3]      + (tgt[i3]      - ps->pos[i3])      * lerp_pos;
            f32 py = ps->pos[i3 + 1u] + (tgt[i3 + 1u] - ps->pos[i3 + 1u]) * lerp_pos;
            f32 pz = ps->pos[i3 + 2u] + (tgt[i3 + 2u] - ps->pos[i3 + 2u]) * lerp_pos;
            ps->pos[i3] = px; ps->pos[i3 + 1u] = py; ps->pos[i3 + 2u] = pz;

            ps->out_pos[i3] = px; ps->out_pos[i3 + 1u] = py; ps->out_pos[i3 + 2u] = pz;

            /* 沿螺旋向上流动的暖金灯串波纹 */
            f32 wave = 0.5f + 0.5f * fsin(elapsed * 2.8f - ph * 3.5f);
            f32 shimmer = 0.72f + 0.48f * wave;
            f32 dim = (mode == MODE_FOCUS) ? 0.55f : ((mode == MODE_SCATTER) ? 0.85f : 1.0f);
            ps->out_size[i] = ps->base_size[i] * (0.85f + 0.35f * wave) * dim;

            f32 warm = ps->tint[i];
            ps->out_color[i3]      = (1.18f + warm * 0.12f) * shimmer * dim;
            ps->out_color[i3 + 1u] = (0.94f - warm * 0.08f) * shimmer * dim;
            ps->out_color[i3 + 2u] = (0.55f - warm * 0.15f) * shimmer * dim;
            visible++;
        } else {
            /* PKIND_STAR：远景星空 */
            ps->out_pos[i3]      = ps->pos_tree[i3];
            ps->out_pos[i3 + 1u] = ps->pos_tree[i3 + 1u];
            ps->out_pos[i3 + 2u] = ps->pos_tree[i3 + 2u];
            f32 tw = 0.55f + 0.45f * fsin(elapsed * 1.4f + ph);
            ps->out_size[i] = ps->base_size[i] * (0.85f + 0.25f * tw);
            f32 cool = ps->tint[i];
            ps->out_color[i3]      = (0.78f + (1.0f - cool) * 0.22f) * tw;
            ps->out_color[i3 + 1u] = 0.86f * tw;
            ps->out_color[i3 + 2u] = (0.85f + cool * 0.20f) * tw;
            visible++;
        }
    }
    return visible;
}

/* ---------- 3. 雪花物理内核（SnowSim） ---------- */

typedef struct {
    u32 n;
    u32 active_n;
    u32 rng;
    f32 *pos;    /* 3n */
    f32 *vel;    /* 2n: fall_speed, sway_amp */
    f32 *phase;  /* n */
} SnowSim;

EXPORT(ssim_new)
SnowSim *ssim_new(u32 n, u32 seed) {
    if (n == 0) return 0;
    SnowSim *ss = (SnowSim *)balloc(sizeof(SnowSim));
    if (!ss) return 0;
    ss->n = n;
    ss->active_n = n;
    ss->rng = seed ? seed : 0x13572468u;
    ss->pos   = (f32 *)balloc(n * 3u * 4u);
    ss->vel   = (f32 *)balloc(n * 2u * 4u);
    ss->phase = (f32 *)balloc(n * 4u);
    if (!ss->pos || !ss->vel || !ss->phase) return 0;
    for (u32 i = 0; i < n * 3u; i++) ss->pos[i] = 0.0f;
    for (u32 i = 0; i < n * 2u; i++) ss->vel[i] = 0.1f;
    for (u32 i = 0; i < n; i++) ss->phase[i] = (f32)i;
    return ss;
}

EXPORT(ssim_set_active_count)
void ssim_set_active_count(SnowSim *ss, u32 count) {
    if (!ss) return;
    ss->active_n = (count <= ss->n) ? count : ss->n;
}

EXPORT(ssim_ptr_pos)   f32 *ssim_ptr_pos(SnowSim *ss)   { return ss ? ss->pos : 0; }
EXPORT(ssim_ptr_vel)   f32 *ssim_ptr_vel(SnowSim *ss)   { return ss ? ss->vel : 0; }
EXPORT(ssim_ptr_phase) f32 *ssim_ptr_phase(SnowSim *ss) { return ss ? ss->phase : 0; }

EXPORT(ssim_update)
void ssim_update(SnowSim *ss, f32 dt, f32 elapsed) {
    if (!ss) return;
    f32 step60 = dt * 60.0f;
    u32 count = ss->active_n;
    u32 rng = ss->rng;

    for (u32 i = 0; i < count; i++) {
        u32 i3 = i * 3u;
        u32 i2 = i * 2u;
        f32 fall = ss->vel[i2];
        f32 sway = ss->vel[i2 + 1u];

        f32 y = ss->pos[i3 + 1u] - fall * step60;
        f32 x = ss->pos[i3] + fsin(elapsed * 1.8f + ss->phase[i]) * sway * 0.12f * step60;
        if (y < -30.0f) {
            y = 30.0f;
            x = (frand01(&rng) - 0.5f) * 100.0f;
            ss->pos[i3 + 2u] = (frand01(&rng) - 0.5f) * 60.0f;
        }
        ss->pos[i3] = x;
        ss->pos[i3 + 1u] = y;
    }
    ss->rng = rng;
}

/* linguist-reindex: 1796986191 */
