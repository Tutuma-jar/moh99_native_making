//! libgpu y la GPU, por software.
//!
//! La GPU de la consola recibía órdenes de 32 bits (GP0: dibujo y VRAM; GP1: pantalla) y pintaba en su VRAM de
//! 1024×512 píxeles de 16 bits. Aquí `Gpu::gp0` interpreta las mismas órdenes y pinta en `video::VRAM`; libgpu
//! (`DrawOTag`, `PutDrawEnv`, `LoadImage`…) las arma igual que el SDK (src/main/game_80016B60.c es su decompilación)
//! y las ejecuta en el acto: no hay cola ni DMA, así que `DrawSync` nunca espera.
//!
//! Qué hace el rasterizador: triángulos y cuadriláteros planos, Gouraud y con textura (4, 8 y 15 bits, CLUT, ventana
//! de textura, modulación por el color), los cuatro modos de semitransparencia, líneas y polilíneas, rectángulos y
//! sprites, el relleno (0x02) y las copias entre VRAM y RAM, con el área de dibujo y el desplazamiento. Sin dithering
//! ni el bit de máscara (el juego no lo usa).

use std::sync::atomic::{AtomicBool, Ordering};
use crate::video::{VRAM, VRAM_H, VRAM_W};
use std::ptr::{addr_of, addr_of_mut};

/// Fin de la tabla de ordenación: el puntero de 24 bits que no apunta a nada.
const OT_END: u32 = 0xFF_FFFF;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Rect {
    pub x: i16,
    pub y: i16,
    pub w: i16,
    pub h: i16,
}

/// DRAWENV de libgpu (src/shell/shell.h).
#[repr(C)]
pub struct DrawEnv {
    clip: Rect,
    ofs: [i16; 2],
    tw: Rect,
    tpage: u16,
    dtd: u8,
    dfe: u8,
    isbg: u8,
    r0: u8,
    g0: u8,
    b0: u8,
    dr_env: [u32; 16],
}

/// DISPENV de libgpu.
#[repr(C)]
pub struct DispEnv {
    disp: Rect,
    screen: Rect,
    isinter: u8,
    isrgb24: u8,
    pad: [u8; 2],
}

/// Lo que la ventana necesita saber de la pantalla.
#[derive(Clone, Copy)]
pub struct Display {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub rgb24: bool,
    pub enabled: bool,
}

#[derive(Clone, Copy, Default)]
struct Vtx {
    x: i32,
    y: i32,
    r: i32,
    g: i32,
    b: i32,
    u: i32,
    v: i32,
}

#[derive(Clone, Copy)]
struct Gpu {
    // Área de dibujo (inclusiva) y desplazamiento.
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    ox: i32,
    oy: i32,
    // Página de textura (E1): base, profundidad (0 4 bits, 1 8, 2 15) y semitransparencia.
    tpx: i32,
    tpy: i32,
    tdepth: u32,
    abr: u32,
    // Ventana de textura (E2), en unidades de 8 píxeles.
    twmx: u32,
    twmy: u32,
    twox: u32,
    twoy: u32,
    // Bit de máscara (E6).
    set_mask: bool,
    check_mask: bool,
    /// Lo que se está pintando es 2D (para el panorámico, gfx.rs): lo que cuelga de la entrada 0 de una vista.
    hud: bool,
    /// Entrada de la tabla de ordenación que se está pintando (0x1FF la primera, 0 la última), o None fuera de una.
    ot_entry: Option<u32>,
    /// Dirección de la orden que se está ejecutando (para `gfx::exact`).
    pkt: usize,
    disp: Display,
}

static mut GPU: Gpu = Gpu {
    x1: 0,
    y1: 0,
    x2: 0,
    y2: 0,
    ox: 0,
    oy: 0,
    tpx: 0,
    tpy: 0,
    tdepth: 0,
    abr: 0,
    twmx: 0,
    twmy: 0,
    twox: 0,
    twoy: 0,
    set_mask: false,
    check_mask: false,
    hud: true,
    ot_entry: None,
    pkt: 0,
    disp: Display { x: 0, y: 0, w: 320, h: 240, rgb24: false, enabled: false },
};
static mut DRAW_SYNC_CB: Option<unsafe extern "C" fn()> = None;

/// Triángulos semitransparentes del escenario con profundidad que esperan a que acabe lo opaco (`flush_deferred`).
struct Deferred {
    m: crate::gfx::Mode,
    mr: crate::gfx::Mode,
    out: Vec<crate::gfx::Vert>,
    out3: Vec<crate::interp::V3>,
    entry: Option<u32>,
    known: bool,
    anchor: Option<(crate::interp::V3, f32, f32)>,
}

static mut DEFERRED: Vec<Deferred> = Vec::new();

/// Pinta (y apunta para los intermedios) lo semitransparente guardado, en el orden de la tabla: al llegar a lo que va
/// delante del escenario (el arma, el marcador) y al acabar la tabla.
unsafe fn flush_deferred() {
    for d in (*addr_of_mut!(DEFERRED)).drain(..) {
        crate::interp::rec_tris(&d.mr, &d.out, &d.out3, d.entry, d.known, d.anchor);
        crate::gfx::triangles(&d.m, &d.out);
    }
}
static mut DEBUG_LEVEL: i32 = 0;

/// Para los savestates (savestate.rs): el estado de la GPU (sin la VRAM, que va aparte).
#[derive(Clone, Copy)]
pub struct Snap(Gpu, Option<unsafe extern "C" fn()>);

pub fn save() -> Snap {
    unsafe { Snap(*gpu(), DRAW_SYNC_CB) }
}

pub fn load(s: &Snap) {
    unsafe {
        *gpu() = s.0;
        DRAW_SYNC_CB = s.1;
    }
}

fn gpu() -> &'static mut Gpu {
    unsafe { &mut *addr_of_mut!(GPU) }
}
fn vram() -> &'static mut [u16; VRAM_W * VRAM_H] {
    unsafe { &mut *addr_of_mut!(VRAM) }
}

pub fn display() -> Display {
    gpu().disp
}

/// Extiende el signo de una coordenada de 11 bits.
fn sx11(v: u32) -> i32 {
    ((v << 21) as i32) >> 21
}

fn rgb15(r: i32, g: i32, b: i32) -> u16 {
    ((r.clamp(0, 255) >> 3) | ((g.clamp(0, 255) >> 3) << 5) | ((b.clamp(0, 255) >> 3) << 10)) as u16
}

impl Gpu {
    fn set_tpage(&mut self, t: u32) {
        self.tpx = ((t & 0xF) * 64) as i32;
        self.tpy = (((t >> 4) & 1) * 256) as i32;
        self.abr = (t >> 5) & 3;
        self.tdepth = ((t >> 7) & 3).min(2);
    }

    /// Mezcla un píxel con lo que hay (semitransparencia) y lo escribe.
    #[inline]
    fn plot(&mut self, x: i32, y: i32, c: u16, semi: bool) {
        let i = y as usize * VRAM_W + x as usize;
        let vr = vram();
        let back = vr[i];
        if self.check_mask && back & 0x8000 != 0 {
            return;
        }
        let mut out = c;
        if semi {
            let (br, bg, bb) = ((back & 31) as i32, ((back >> 5) & 31) as i32, ((back >> 10) & 31) as i32);
            let (fr, fg, fb) = ((c & 31) as i32, ((c >> 5) & 31) as i32, ((c >> 10) & 31) as i32);
            let f = |b: i32, f: i32| -> i32 {
                match self.abr {
                    0 => (b + f) >> 1,
                    1 => (b + f).min(31),
                    2 => (b - f).max(0),
                    _ => (b + (f >> 2)).min(31),
                }
            };
            out = (f(br, fr) | (f(bg, fg) << 5) | (f(bb, fb) << 10)) as u16 | (c & 0x8000);
        }
        if self.set_mask {
            out |= 0x8000;
        }
        vr[i] = out;
    }

    /// El texel (u, v) de la página y CLUT dadas; 0 es transparente.
    #[inline]
    fn texel(&self, u: i32, v: i32, clut: u32) -> u16 {
        let u = ((u as u32 & 0xFF) & !(self.twmx * 8)) | ((self.twox & self.twmx) * 8);
        let v = ((v as u32 & 0xFF) & !(self.twmy * 8)) | ((self.twoy & self.twmy) * 8);
        let vr = vram();
        let row = ((self.tpy as u32 + v) as usize & (VRAM_H - 1)) * VRAM_W;
        let cx = ((clut & 0x3F) * 16) as usize;
        let cy = ((clut >> 6) & 0x1FF) as usize;
        match self.tdepth {
            0 => {
                let w = vr[row + ((self.tpx as u32 + u / 4) as usize & (VRAM_W - 1))];
                let idx = (w >> ((u & 3) * 4)) & 0xF;
                vr[cy * VRAM_W + ((cx + idx as usize) & (VRAM_W - 1))]
            }
            1 => {
                let w = vr[row + ((self.tpx as u32 + u / 2) as usize & (VRAM_W - 1))];
                let idx = (w >> ((u & 1) * 8)) & 0xFF;
                vr[cy * VRAM_W + ((cx + idx as usize) & (VRAM_W - 1))]
            }
            _ => vr[row + ((self.tpx as u32 + u) as usize & (VRAM_W - 1))],
        }
    }

    /// Color final de un píxel con textura: el texel modulado por el color (128 = tal cual) salvo en crudo.
    #[inline]
    fn shade_tex(t: u16, r: i32, g: i32, b: i32, raw: bool) -> u16 {
        if raw {
            return t;
        }
        let m = |c: u16, k: i32| ((c as i32 * k) >> 7).min(31) as u16;
        m(t & 31, r) | (m((t >> 5) & 31, g) << 5) | (m((t >> 10) & 31, b) << 10) | (t & 0x8000)
    }

    fn triangle(&mut self, mut v: [Vtx; 3], gouraud: bool, tex: Option<u32>, semi: bool, raw: bool) {
        let edge = |a: &Vtx, b: &Vtx, px: i32, py: i32| -> i64 {
            (b.x - a.x) as i64 * (py - a.y) as i64 - (b.y - a.y) as i64 * (px - a.x) as i64
        };
        let mut area = edge(&v[0], &v[1], v[2].x, v[2].y);
        if area == 0 {
            return;
        }
        if area < 0 {
            v.swap(1, 2);
            area = -area;
        }
        let minx = v.iter().map(|p| p.x).min().unwrap();
        let maxx = v.iter().map(|p| p.x).max().unwrap();
        let miny = v.iter().map(|p| p.y).min().unwrap();
        let maxy = v.iter().map(|p| p.y).max().unwrap();
        // La GPU no dibuja polígonos de más de 1023×511.
        if maxx - minx > 1023 || maxy - miny > 511 {
            return;
        }
        let (x0, x1) = (minx.max(self.x1), maxx.min(self.x2));
        let (y0, y1) = (miny.max(self.y1), maxy.min(self.y2));
        if x0 > x1 || y0 > y1 {
            return;
        }
        crate::gfx::mark_rows(y0, y1);
        // Regla arriba-izquierda: un píxel justo en un lado solo es del triángulo si el lado es de arriba o de la
        // izquierda; así dos triángulos que comparten lado no lo pintan dos veces.
        let bias = |a: &Vtx, b: &Vtx| -> i64 {
            let (dx, dy) = (b.x - a.x, b.y - a.y);
            if dy < 0 || (dy == 0 && dx > 0) {
                0
            } else {
                -1
            }
        };
        let (b0, b1, b2) = (bias(&v[1], &v[2]), bias(&v[2], &v[0]), bias(&v[0], &v[1]));
        let flat = (v[0].r, v[0].g, v[0].b);
        for y in y0..=y1 {
            let mut w0 = edge(&v[1], &v[2], x0, y);
            let mut w1 = edge(&v[2], &v[0], x0, y);
            let mut w2 = edge(&v[0], &v[1], x0, y);
            let (s0, s1, s2) = (-(v[2].y - v[1].y) as i64, -(v[0].y - v[2].y) as i64, -(v[1].y - v[0].y) as i64);
            for x in x0..=x1 {
                if w0 + b0 >= 0 && w1 + b1 >= 0 && w2 + b2 >= 0 {
                    let lerp = |a: i32, b: i32, c: i32| -> i32 {
                        ((w0 * a as i64 + w1 * b as i64 + w2 * c as i64) / area) as i32
                    };
                    let (r, g, b) = if gouraud {
                        (lerp(v[0].r, v[1].r, v[2].r), lerp(v[0].g, v[1].g, v[2].g), lerp(v[0].b, v[1].b, v[2].b))
                    } else {
                        flat
                    };
                    match tex {
                        Some(clut) => {
                            let t = self.texel(lerp(v[0].u, v[1].u, v[2].u), lerp(v[0].v, v[1].v, v[2].v), clut);
                            if t != 0 {
                                let c = Self::shade_tex(t, r, g, b, raw);
                                self.plot(x, y, c, semi && t & 0x8000 != 0);
                            }
                        }
                        None => self.plot(x, y, rgb15(r, g, b), semi),
                    }
                }
                w0 += s0;
                w1 += s1;
                w2 += s2;
            }
        }
    }

    fn line(&mut self, a: Vtx, b: Vtx, gouraud: bool, semi: bool) {
        let (dx, dy) = (b.x - a.x, b.y - a.y);
        if dx.abs() > 1023 || dy.abs() > 511 {
            return;
        }
        let n = dx.abs().max(dy.abs());
        crate::gfx::mark_rows(a.y.min(b.y).max(self.y1), a.y.max(b.y).min(self.y2));
        for i in 0..=n {
            let t = |p: i32, q: i32| if n == 0 { p } else { p + (q - p) * i / n };
            let (x, y) = (t(a.x, b.x), t(a.y, b.y));
            if x < self.x1 || x > self.x2 || y < self.y1 || y > self.y2 {
                continue;
            }
            let c = if gouraud { rgb15(t(a.r, b.r), t(a.g, b.g), t(a.b, b.b)) } else { rgb15(a.r, a.g, a.b) };
            self.plot(x, y, c, semi);
        }
    }

    fn rect(&mut self, x: i32, y: i32, w: i32, h: i32, col: (i32, i32, i32), tex: Option<(i32, i32, u32)>, semi: bool, raw: bool) {
        let (x0, x1) = (x.max(self.x1), (x + w - 1).min(self.x2));
        let (y0, y1) = (y.max(self.y1), (y + h - 1).min(self.y2));
        if y0 <= y1 {
            crate::gfx::mark_rows(y0, y1);
        }
        for py in y0..=y1 {
            for px in x0..=x1 {
                match tex {
                    Some((u, v, clut)) => {
                        let t = self.texel(u + (px - x), v + (py - y), clut);
                        if t != 0 {
                            let c = Self::shade_tex(t, col.0, col.1, col.2, raw);
                            self.plot(px, py, c, semi && t & 0x8000 != 0);
                        }
                    }
                    None => self.plot(px, py, rgb15(col.0, col.1, col.2), semi),
                }
            }
        }
    }

    /// Número de palabras de la orden GP0 `w` (con la primera), o 0 si es una polilínea (hasta la marca de fin).
    fn cmd_len(w: u32) -> usize {
        let op = w >> 24;
        match op {
            0x02 => 3,
            0x20..=0x3F => {
                let n = if op & 8 != 0 { 4 } else { 3 };
                let per = 1 + (op & 4 != 0) as usize + (op & 0x10 != 0) as usize;
                1 + n * per - (op & 0x10 != 0) as usize
            }
            0x40..=0x5F => {
                if op & 8 != 0 {
                    0
                } else if op & 0x10 != 0 {
                    4
                } else {
                    3
                }
            }
            0x60..=0x7F => 2 + (op & 4 != 0) as usize + (op & 0x18 == 0) as usize,
            0x80..=0x9F => 4,
            0xA0..=0xBF | 0xC0..=0xDF => 3,
            _ => 1,
        }
    }

    /// Ejecuta las órdenes GP0 de `p` (n palabras).
    unsafe fn gp0_block(&mut self, p: *const u32, n: usize) {
        let mut i = 0;
        while i < n {
            let w = *p.add(i);
            let op = w >> 24;
            let mut len = Self::cmd_len(w);
            if len == 0 {
                // polilínea: color, xy, [color], xy… hasta 0x5xxx5xxx
                let g = op & 0x10 != 0;
                let mut j = i + 2;
                loop {
                    if j >= n {
                        break;
                    }
                    if *p.add(j) & 0xF000_F000 == 0x5000_5000 {
                        j += 1;
                        break;
                    }
                    j += if g { 2 } else { 1 };
                }
                len = j - i;
            }
            if op == 0xA0 {
                // CPU→VRAM dentro de un paquete: los píxeles van detrás
                let wh = *p.add(i + 2);
                let pix = ((wh & 0xFFFF) * (wh >> 16) + 1) / 2;
                self.cpu_to_vram(*p.add(i + 1), wh, p.add(i + 3) as *const u16);
                len = 3 + pix as usize;
            } else if i + len <= n {
                let words = std::slice::from_raw_parts(p.add(i), len);
                self.pkt = p.add(i) as usize;
                self.command(words);
                self.pkt = 0;
            }
            i += len;
        }
    }

    fn command(&mut self, c: &[u32]) {
        let op = c[0] >> 24;
        // Sin dibujar (rollback, `set_nodraw`): ni los rellenos ni las primitivas, en la VRAM ni en la tarjeta gráfica.
        // Lo demás (el estado de la GPU, las copias y subidas a la VRAM) sigue igual.
        if NODRAW.load(Ordering::Relaxed) && matches!(op, 0x02 | 0x20..=0x7F) {
            return;
        }
        let col = |w: u32| ((w & 0xFF) as i32, ((w >> 8) & 0xFF) as i32, ((w >> 16) & 0xFF) as i32);
        match op {
            0x02 => {
                let (r, g, b) = col(c[0]);
                let (x, y) = ((c[1] & 0x3F0) as i32, ((c[1] >> 16) & 0x1FF) as i32);
                let (w, h) = ((((c[2] & 0x3FF) + 15) & !15) as i32, ((c[2] >> 16) & 0x1FF) as i32);
                if !soft_skip() {
                    fill(x, y, w, h, rgb15(r, g, b));
                }
                crate::interp::rec_fill(x, y, w, h, c[0] & 0xFF_FFFF);
                crate::gfx::fill(x, y, w, h, c[0] & 0xFF_FFFF);
            }
            0x20..=0x3F => {
                let gouraud = op & 0x10 != 0;
                let textured = op & 4 != 0;
                let n = if op & 8 != 0 { 4 } else { 3 };
                let mut vs = [Vtx::default(); 4];
                let mut hv = [crate::gfx::Vert { x: 0.0, y: 0.0, color: 0, u: 0.0, v: 0.0, w: 1.0, c: [0.0; 3] }; 4];
                let mut k = 0;
                let mut clut = 0;
                let mut words = [0u32; 4];
                let mut addrs = [0usize; 4];
                for (vi, vx) in vs.iter_mut().enumerate().take(n) {
                    let cw = if vi == 0 || !gouraud {
                        c[0]
                    } else {
                        k += 1;
                        c[k]
                    };
                    let (r, g, b) = col(cw);
                    k += 1;
                    let xy = c[k];
                    addrs[vi] = if self.pkt != 0 { self.pkt + k * 4 } else { 0 };
                    vx.x = sx11(xy & 0xFFFF) + self.ox;
                    vx.y = sx11(xy >> 16) + self.oy;
                    vx.r = r;
                    vx.g = g;
                    vx.b = b;
                    if textured {
                        k += 1;
                        let uv = c[k];
                        vx.u = (uv & 0xFF) as i32;
                        vx.v = ((uv >> 8) & 0xFF) as i32;
                        if vi == 0 {
                            clut = uv >> 16;
                        } else if vi == 1 {
                            self.set_tpage(uv >> 16);
                        }
                    }
                    words[vi] = xy;
                    hv[vi] = crate::gfx::Vert { x: 0.0, y: 0.0, color: cw & 0xFF_FFFF, u: vx.u as f32, v: vx.v as f32, w: 1.0, c: [0.0; 3] };
                }
                let mut pos = [crate::gfx::VPos::default(); 4];
                // Vértices que vienen de los modelos del C (port_gte_stsxy): solo esos se recortan contra el plano cercano
                // aquí; el escenario ya lo recorta comp.rs.
                let mut from_c = [false; 4];
                let mut center_w = None;
                // Lo 2D que el juego pone en píxeles fijos (las bandas del cielo, gfx::plain) va donde dice: si una
                // esquina coincide con el píxel de un vértice 3D, no debe tomar su posición (abría rayas negras).
                // Lo mismo con todo lo de la entrada 0 (marcador, anillo de vida, iconos): si una esquina caía en el píxel
                // de un vértice del mundo, se movía con él (rayas entre los trozos del anillo, iconos que tiemblan).
                if crate::gfx::plain(self.pkt) || self.ot_entry == Some(0) {
                    for (p, &w) in pos.iter_mut().zip(&words).take(n) {
                        let sx = |v: u32| (((v << 21) as i32) >> 21) as f32;
                        *p = crate::gfx::VPos { x: sx(w & 0xFFFF), y: sx(w >> 16), w: f32::NAN, ..Default::default() };
                    }
                    // La aguja de la brújula: su X ya viene estrechada por el GTE en panorámico y la tarjeta la estrecharía
                    // otra vez con el resto del HUD (quedaba más estrecha que el anillo): se ensancha alrededor de su centro.
                    if crate::gfx::wide() && crate::gfx::gte_hud(self.pkt) {
                        let cx = pos[..n].iter().map(|p| p.x).sum::<f32>() / n as f32;
                        pos[..n].iter_mut().for_each(|p| p.x = cx + (p.x - cx) * 4.0 / 3.0);
                    }
                } else {
                    crate::gfx::polygon_pos(&words[..n], &mut pos[..n]);
                    // Los vértices que el C guardó desde el GTE (port_gte_stsxy) dicen dónde caen de verdad.
                    for i in 0..n {
                        if addrs[i] != 0 {
                            if let Some(e) = crate::gfx::vert_exact(addrs[i], words[i]) {
                                pos[i] = e;
                                from_c[i] = true;
                            }
                        }
                    }
                    center_w = crate::gfx::sprite_subpixel(&words[..n], &mut pos[..n]);
                    // Los triángulos que recorta comp.rs dicen sus posiciones exactas (las de la tabla pueden estar
                    // recortadas a ±1023 y repetidas).
                    if n == 3 {
                        if let Some(e) = crate::gfx::exact(self.pkt, &words[..3]) {
                            pos[..3].copy_from_slice(&e);
                            from_c = [false; 4];
                        }
                    }
                }
                for (h, p) in hv.iter_mut().zip(&pos).take(n) {
                    h.x = p.x + self.ox as f32;
                    h.y = p.y + self.oy as f32;
                    h.w = p.w;
                    h.c = p.v3.c;
                }
                if textured {
                    let a = |i: usize, j: usize, k: usize| {
                        ((hv[j].x - hv[i].x) * (hv[k].y - hv[i].y) - (hv[k].x - hv[i].x) * (hv[j].y - hv[i].y)).abs() / 2.0
                    };
                    let area = a(0, 1, 2) + if n == 4 { a(1, 2, 3) } else { 0.0 };
                    crate::gfx::persp_stat(&pos[..n], area);
                }
                // Corrección de perspectiva solo si se sabe la profundidad de todos sus vértices.
                let known = !hv[..n].iter().any(|v| v.w.is_nan());
                if !known {
                    hv.iter_mut().for_each(|v| v.w = 1.0);
                }
                // Los sprites montados alrededor de un punto proyectado (humo, fogonazos, chispas, sangre) van con una sola
                // profundidad en todas sus esquinas (sin deformar la textura): la de ese punto menos su radio, para que solo
                // los tape lo que está claramente delante (un fogonazo junto a una pared no queda cortado en recto), y no
                // se vean a través de lo que el búfer de profundidad pone delante.
                let world = crate::gfx::depth() && self.ot_entry.is_some_and(|e| (2..=0x1FD).contains(&e));
                let flat = match center_w {
                    Some((wc, h)) if !known && world => {
                        let (cx, cy) = (hv[..n].iter().map(|v| v.x).sum::<f32>() / n as f32, hv[..n].iter().map(|v| v.y).sum::<f32>() / n as f32);
                        let kx = if crate::gfx::wide() { 0.75 } else { 1.0 };
                        let half = hv[..n].iter().map(|v| ((v.x - cx).abs() / kx).max((v.y - cy).abs())).fold(0.0, f32::max);
                        let w = (wc - half * wc / h).max(wc * 0.25);
                        hv.iter_mut().for_each(|v| v.w = w);
                        true
                    }
                    _ => false,
                };
                if world {
                    crate::gfx::depth_stat(if known { 0 } else if flat { 1 } else { 2 });
                }
                let tex = textured.then_some(clut);
                let semi = op & 2 != 0;
                let raw = op & 1 != 0;
                if !soft_skip() {
                    self.triangle([vs[0], vs[1], vs[2]], gouraud, tex, semi, raw);
                    if n == 4 {
                        self.triangle([vs[1], vs[2], vs[3]], gouraud, tex, semi, raw);
                    }
                }
                if self.ot_entry.is_some_and(|e| (2..=0x1FD).contains(&e)) {
                    note_scene(self.x1, self.y1);
                }
                if crate::gfx::active() {
                    let mut m = self.hw_mode(tex, semi, raw);
                    // Búfer de profundidad para lo 3D del escenario: las entradas 2-0x1FD (en la 0x1FF y la 0x1FE van
                    // el cielo, las estrellas y la luna; en la 1, el arma, la mira y el visor; en la 0, el marcador).
                    m.zbuf = self.ot_entry.filter(|e| (known || flat) && crate::gfx::depth() && (2..=0x1FD).contains(e));
                    // Niebla por píxel (fog.rs): si se sabe el color sin niebla de los vértices y con qué curva.
                    if known && crate::fog::on() {
                        let mut f = None;
                        let mut raw = [0u32; 4];
                        let ok = (0..n).all(|i| match crate::fog::lookup(addrs[i], words[i], hv[i].color) {
                            Some((c, cv)) if f.is_none_or(|x| x == cv) => {
                                raw[i] = c;
                                f = Some(cv);
                                true
                            }
                            _ => false,
                        });
                        if ok {
                            for i in 0..n {
                                hv[i].color = raw[i];
                            }
                            m.fog = f;
                        }
                    }
                    // La luz de los fogonazos (light.rs), en lo 3D de lo que se sabe la posición en el espacio de la cámara.
                    if known && self.ot_entry.is_some_and(|e| (1..=0x1FD).contains(&e)) && pos[..n].iter().all(|p| p.v3.frame != 0) {
                        m.light = crate::light::nearest(&hv[..n]);
                    }
                    // Los mismos que descarta la GPU (más de 1023×511), con las posiciones enteras; salvo que se sepa
                    // dónde caen de verdad sus vértices (lo que está muy cerca: extras.rs).
                    let big_ok = known && crate::extras::near_clip();
                    let fits = |t: [usize; 3]| {
                        let (xs, ys) = (t.map(|i| vs[i].x), t.map(|i| vs[i].y));
                        let span = |a: [i32; 3]| a.iter().max().unwrap() - a.iter().min().unwrap();
                        span(xs) <= 1023 && span(ys) <= 511
                    };
                    let mut out = Vec::with_capacity(6);
                    let mut out3 = Vec::with_capacity(6);
                    for t in [[0, 1, 2], [1, 2, 3]].into_iter().take(n - 2) {
                        // Muy cerca de la cámara o detrás (un cuerpo en el suelo al pasar por encima): recortado contra
                        // el plano cercano con su posición en el espacio de la cámara; sin ella, fuera (la consola lo
                        // pintaba con los vértices en el borde, estirado por toda la pantalla).
                        let near = |i: usize| pos[i].proj[0] * NEAR_K;
                        if known && t.iter().all(|&i| from_c[i]) && t.iter().any(|&i| pos[i].w < near(i)) {
                            if t.iter().all(|&i| pos[i].proj[0] > 0.0) {
                                let (o, o3) = near_clip(t.map(|i| (hv[i], pos[i])), (self.ox, self.oy));
                                out.extend(o);
                                out3.extend(o3);
                            }
                            continue;
                        }
                        // Un vértice detrás de la cámara en algo que no se recorta aquí: no hay dónde ponerlo.
                        if known && t.iter().any(|&i| pos[i].w <= 0.0) {
                            continue;
                        }
                        if big_ok || fits(t) {
                            out.extend(t.map(|i| hv[i]));
                            out3.extend(t.map(|i| pos[i].v3));
                        }
                    }
                    // Los intermedios (interp.rs) pintan sin profundidad lo que no la sabe por sus vértices, como antes.
                    let mut mr = m;
                    if flat {
                        mr.zbuf = None;
                    }
                    // Un sprite montado alrededor de un punto proyectado (humo, polvo de los impactos): los intermedios lo
                    // mueven entero con ese punto, sin lo 3D de sus esquinas (alguna caía a veces en el píxel de un
                    // vértice del escenario, se iba con él y el sprite se estiraba al mover la cámara).
                    let mut anchor = None;
                    if !known && n == 4 && self.ot_entry.is_some_and(|e| (2..=0x1FD).contains(&e)) && crate::gfx::is_sprite(&words, &pos) {
                        out3.iter_mut().for_each(|v| *v = Default::default());
                        anchor = crate::gfx::sprite_center(&words).map(|p| (p.v3, p.x + self.ox as f32, p.y + self.oy as f32));
                    }
                    // Lo semitransparente del escenario con profundidad, al final (después de todo lo opaco): no la
                    // escribe, y algo opaco de detrás que la tabla pusiera delante lo tapaba (el agua del desagüe del
                    // 1-3 con el suelo de debajo, un triángulo largo que llega hasta la cámara: se veía negra).
                    if m.semi.is_some() && m.zbuf.is_some() {
                        unsafe { (*addr_of_mut!(DEFERRED)).push(Deferred { m, mr, out, out3, entry: self.ot_entry, known, anchor }) };
                    } else {
                        crate::interp::rec_tris(&mr, &out, &out3, self.ot_entry, known, anchor);
                        crate::gfx::triangles(&m, &out);
                    }
                }
            }
            0x40..=0x5F => {
                let gouraud = op & 0x10 != 0;
                let semi = op & 2 != 0;
                let mut pts = Vec::new();
                let mut xys = Vec::new();
                let mut k = 1;
                let mut cw = c[0];
                while k < c.len() {
                    if k > 1 && c[k] & 0xF000_F000 == 0x5000_5000 {
                        break;
                    }
                    if gouraud && k > 1 {
                        cw = c[k];
                        k += 1;
                        if k >= c.len() {
                            break;
                        }
                    }
                    let (r, g, b) = col(cw);
                    let xy = c[k];
                    pts.push(Vtx { x: sx11(xy & 0xFFFF) + self.ox, y: sx11(xy >> 16) + self.oy, r, g, b, u: 0, v: 0 });
                    xys.push(xy);
                    k += 1;
                }
                for s in pts.windows(2) {
                    if !soft_skip() {
                        self.line(s[0], s[1], gouraud, semi);
                    }
                }
                if crate::gfx::active() {
                    let m = self.hw_mode(None, semi, false);
                    let hv = |p: &Vtx, c: &Vtx| crate::gfx::Vert {
                        x: p.x as f32,
                        y: p.y as f32,
                        color: (c.r | (c.g << 8) | (c.b << 16)) as u32,
                        u: 0.0,
                        v: 0.0,
                        w: 1.0,
                        c: [0.0; 3],
                    };
                    // Las líneas del escenario (trazadoras) con la profundidad de sus extremos, si salieron del GTE: así no
                    // se ven a través de lo que el búfer de profundidad pone delante.
                    let world = crate::gfx::depth() && self.ot_entry.is_some_and(|e| (2..=0x1FD).contains(&e));
                    for (j, s) in pts.windows(2).enumerate() {
                        if (s[1].x - s[0].x).abs() <= 1023 && (s[1].y - s[0].y).abs() <= 511 {
                            let c1 = if gouraud { &s[1] } else { &s[0] };
                            let (a, b) = (hv(&s[0], &s[0]), hv(&s[1], c1));
                            crate::interp::rec_line(&m, a, b, self.ot_entry);
                            let mut mz = m;
                            let (mut az, mut bz) = (a, b);
                            if world {
                                let mut p = [crate::gfx::VPos::default(); 2];
                                crate::gfx::polygon_pos(&[xys[j], xys[j + 1]], &mut p);
                                let ok = p.iter().all(|p| p.w > 0.0);
                                if ok {
                                    (az.w, bz.w) = (p[0].w, p[1].w);
                                    mz.zbuf = self.ot_entry;
                                }
                                crate::gfx::depth_stat(if ok { 3 } else { 4 });
                            }
                            crate::gfx::line(&mz, az, bz);
                        }
                    }
                }
            }
            0x60..=0x7F => {
                let textured = op & 4 != 0;
                let xy = c[1];
                let x = sx11(xy & 0xFFFF) + self.ox;
                let y = sx11(xy >> 16) + self.oy;
                let mut k = 2;
                let tex = if textured {
                    let uv = c[2];
                    k = 3;
                    Some(((uv & 0xFF) as i32, ((uv >> 8) & 0xFF) as i32, uv >> 16))
                } else {
                    None
                };
                let (w, h) = match (op >> 3) & 3 {
                    0 => ((c[k] & 0x3FF) as i32, ((c[k] >> 16) & 0x1FF) as i32),
                    1 => (1, 1),
                    2 => (8, 8),
                    _ => (16, 16),
                };
                if !soft_skip() {
                    self.rect(x, y, w, h, col(c[0]), tex, op & 2 != 0, op & 1 != 0);
                }
                if crate::gfx::active() {
                    // Los sprites usan la página de textura que haya puesta (E1).
                    let m = self.hw_mode(tex.map(|t| t.2), op & 2 != 0, op & 1 != 0);
                    let uv = tex.map_or((0, 0), |t| (t.0, t.1));
                    // Las estrellas (puntos al fondo de la tabla que salen del GTE): en su posición de verdad, sin
                    // redondear al píxel de la consola, y los intermedios las giran con el cielo.
                    let mut at = None;
                    if self.ot_entry.is_some_and(|e| e >= 0x1FE) {
                        let mut p = [crate::gfx::VPos::default()];
                        crate::gfx::polygon_pos(&[xy], &mut p);
                        if p[0].v3.kind == crate::interp::SKY {
                            at = Some((p[0].v3, p[0].x + self.ox as f32, p[0].y + self.oy as f32));
                        }
                    }
                    crate::interp::rec_rect(&m, x, y, w, h, c[0] & 0xFF_FFFF, uv, self.ot_entry, at);
                    match at {
                        Some((_, ax, ay)) => crate::gfx::rect_f(&m, ax, ay, w as f32, h as f32, c[0] & 0xFF_FFFF, uv),
                        None => crate::gfx::rect(&m, x, y, w, h, c[0] & 0xFF_FFFF, uv),
                    }
                }
            }
            0x80..=0x9F => {
                let (sx, sy) = ((c[1] & 0x3FF) as i32, ((c[1] >> 16) & 0x1FF) as i32);
                let (dx, dy) = ((c[2] & 0x3FF) as i32, ((c[2] >> 16) & 0x1FF) as i32);
                let (w, h) = ((c[3] & 0xFFFF) as i32, (c[3] >> 16) as i32);
                move_image(sx, sy, w, h, dx, dy);
                crate::interp::rec_abort();
                crate::gfx::copy(sx, sy, w, h, dx, dy);
            }
            0xE1 => self.set_tpage(c[0]),
            0xE2 => {
                self.twmx = c[0] & 31;
                self.twmy = (c[0] >> 5) & 31;
                self.twox = (c[0] >> 10) & 31;
                self.twoy = (c[0] >> 15) & 31;
            }
            0xE3 => {
                self.x1 = (c[0] & 0x3FF) as i32;
                self.y1 = ((c[0] >> 10) & 0x1FF) as i32;
            }
            0xE4 => {
                self.x2 = (c[0] & 0x3FF) as i32;
                self.y2 = ((c[0] >> 10) & 0x1FF) as i32;
            }
            0xE5 => {
                self.ox = sx11(c[0] & 0x7FF);
                self.oy = sx11((c[0] >> 11) & 0x7FF);
            }
            0xE6 => {
                self.set_mask = c[0] & 1 != 0;
                self.check_mask = c[0] & 2 != 0;
            }
            _ => {}
        }
    }

    unsafe fn cpu_to_vram(&mut self, xy: u32, wh: u32, src: *const u16) {
        let r = Rect {
            x: (xy & 0x3FF) as i16,
            y: ((xy >> 16) & 0x1FF) as i16,
            w: (wh & 0xFFFF) as i16,
            h: (wh >> 16) as i16,
        };
        load_image(&r, src);
        crate::gfx::upload(r.x as i32, r.y as i32, r.w as i32, r.h as i32);
    }

    /// Lo que el renderizador por GPU necesita saber de una primitiva.
    fn hw_mode(&self, clut: Option<u32>, semi: bool, raw: bool) -> crate::gfx::Mode {
        crate::gfx::Mode {
            area: (self.x1, self.y1, self.x2, self.y2),
            tex: clut.map(|c| (c, self.tpx, self.tpy, self.tdepth)),
            win: self.twmx | (self.twmy << 5) | (self.twox << 10) | (self.twoy << 15),
            semi: semi.then_some(self.abr),
            raw,
            hud: self.hud && crate::gfx::wide(),
            zbuf: None,
            fog: None,
            light: None,
        }
    }
}

fn fill(x: i32, y: i32, w: i32, h: i32, c: u16) {
    let vr = vram();
    crate::gfx::mark_rows(y, y + h - 1);
    for py in y..y + h {
        for px in x..x + w {
            vr[(py as usize & (VRAM_H - 1)) * VRAM_W + (px as usize & (VRAM_W - 1))] = c;
        }
    }
}

fn move_image(sx: i32, sy: i32, w: i32, h: i32, dx: i32, dy: i32) {
    let vr = vram();
    let mut tmp = Vec::with_capacity((w * h).max(0) as usize);
    for y in 0..h {
        for x in 0..w {
            tmp.push(vr[((sy + y) as usize & (VRAM_H - 1)) * VRAM_W + ((sx + x) as usize & (VRAM_W - 1))]);
        }
    }
    let mut it = tmp.into_iter();
    crate::gfx::mark_rows(dy, dy + h - 1);
    for y in 0..h {
        for x in 0..w {
            vr[((dy + y) as usize & (VRAM_H - 1)) * VRAM_W + ((dx + x) as usize & (VRAM_W - 1))] = it.next().unwrap();
        }
    }
}

unsafe fn load_image(r: &Rect, src: *const u16) {
    let vr = vram();
    crate::gfx::mark_rows(r.y as i32, r.y as i32 + r.h as i32 - 1);
    let mut s = src;
    for y in 0..r.h as i32 {
        for x in 0..r.w as i32 {
            let i = ((r.y as i32 + y) as usize & (VRAM_H - 1)) * VRAM_W + ((r.x as i32 + x) as usize & (VRAM_W - 1));
            vr[i] = s.read_unaligned();
            s = s.add(1);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// libgpu

/// 0: todo a cero (y la pantalla apagada). 1 cancela lo que se esté dibujando y 3 reinicia sin tocar la pantalla: aquí
/// no hay nada en curso.
#[no_mangle]
pub unsafe extern "C" fn ResetGraph(mode: i32) -> i32 {
    if mode == 0 {
        let g = gpu();
        g.x1 = 0;
        g.y1 = 0;
        g.x2 = 0;
        g.y2 = 0;
        g.ox = 0;
        g.oy = 0;
        g.set_tpage(0);
        g.disp.enabled = false;
        DRAW_SYNC_CB = None;
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn SetGraphDebug(level: i32) -> i32 {
    std::mem::replace(&mut *addr_of_mut!(DEBUG_LEVEL), level)
}

#[no_mangle]
pub unsafe extern "C" fn DrawSyncCallback(f: Option<unsafe extern "C" fn()>) -> Option<unsafe extern "C" fn()> {
    std::mem::replace(&mut *addr_of_mut!(DRAW_SYNC_CB), f)
}

#[no_mangle]
pub extern "C" fn SetDispMask(on: i32) {
    gpu().disp.enabled = on != 0;
}

/// Todo se dibuja en el acto: no hay nada que esperar.
#[no_mangle]
pub extern "C" fn DrawSync(_mode: i32) -> i32 {
    0
}

unsafe fn after_draw() {
    if let Some(cb) = DRAW_SYNC_CB {
        cb();
    }
}

#[no_mangle]
pub unsafe extern "C" fn LoadImage(r: *const Rect, p: *const u32) -> i32 {
    let r = &*r;
    load_image(r, p as *const u16);
    crate::gfx::upload(r.x as i32, r.y as i32, r.w as i32, r.h as i32);
    0
}

#[no_mangle]
pub unsafe extern "C" fn StoreImage(r: *const Rect, p: *mut u32) -> i32 {
    let r = &*r;
    let vr = vram();
    let mut d = p as *mut u16;
    for y in 0..r.h as i32 {
        for x in 0..r.w as i32 {
            let i = ((r.y as i32 + y) as usize & (VRAM_H - 1)) * VRAM_W + ((r.x as i32 + x) as usize & (VRAM_W - 1));
            d.write_unaligned(vr[i]);
            d = d.add(1);
        }
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn MoveImage(r: *const Rect, x: i32, y: i32) -> i32 {
    let r = &*r;
    move_image(r.x as i32, r.y as i32, r.w as i32, r.h as i32, x, y);
    crate::gfx::copy(r.x as i32, r.y as i32, r.w as i32, r.h as i32, x, y);
    0
}

#[no_mangle]
pub unsafe extern "C" fn ClearImage(r: *const Rect, red: u8, green: u8, blue: u8) -> i32 {
    let r = &*r;
    fill(r.x as i32, r.y as i32, r.w as i32, r.h as i32, rgb15(red as i32, green as i32, blue as i32));
    crate::gfx::fill(r.x as i32, r.y as i32, r.w as i32, r.h as i32, red as u32 | (green as u32) << 8 | (blue as u32) << 16);
    0
}

/// Tabla de ordenación hacia delante: cada entrada apunta a la siguiente; la última, al final.
#[no_mangle]
pub unsafe extern "C" fn ClearOTag(ot: *mut u32, n: i32) -> *mut u32 {
    for i in 0..n.max(0) as usize {
        *ot.add(i) = if i + 1 < n as usize { ot.add(i + 1) as u32 & OT_END } else { OT_END };
    }
    ot
}

/// Hacia atrás (la que usa el juego): cada entrada apunta a la anterior y se dibuja desde la última.
#[no_mangle]
pub unsafe extern "C" fn ClearOTagR(ot: *mut u32, n: i32) -> *mut u32 {
    for i in 0..n.max(0) as usize {
        *ot.add(i) = if i == 0 { OT_END } else { ot.add(i - 1) as u32 & OT_END };
    }
    ot
}

/// Sin dibujar: el juego corre igual (monta sus tablas de ordenación, posa los modelos, mira qué se ve), pero la GPU no
/// pinta las primitivas. Es lo que se ahorra al rehacer fotogramas en el rollback (casi todo el tiempo de un fotograma
/// es pintar). Lo único que cambia es la VRAM: el juego no la lee (no usa StoreImage), así que su lógica sale igual.
static NODRAW: AtomicBool = AtomicBool::new(false);

/// En las misiones con el renderizador por GPU, la VRAM de la consola no se pinta: lo que se ve lo pinta la tarjeta, y
/// el juego no lee la VRAM (ver replay.rs, que entonces no la compara). Pintarla costaba unos 20 ms por fotograma del
/// juego, y los picos hacían perder retrazados. Lo que no es una primitiva (subidas, copias, rellenos de `ClearImage`)
/// sigue igual. `MOH_SOFTRASTER=1` la pinta siempre.
static SOFT_SKIP: AtomicBool = AtomicBool::new(false);

pub fn soft_skip() -> bool {
    SOFT_SKIP.load(Ordering::Relaxed)
}

/// Se ha cargado un overlay: `level`, si es una misión.
/// Dónde se ha pintado escenario en 3D (la esquina de la zona de dibujo) y en qué retrazado, por última vez.
static mut SCENES: Vec<(i32, i32, u32)> = Vec::new();

fn note_scene(x: i32, y: i32) {
    let now = crate::psx::sys::vsync_count();
    let s = unsafe { &mut *addr_of_mut!(SCENES) };
    match s.iter_mut().find(|e| e.0 == x && e.1 == y) {
        Some(e) => e.2 = now,
        None => s.push((x, y, now)),
    }
}

/// Si lo que se enseña desde (`x`, `y`) es el escenario en 3D (pintado hace poco en esa zona): el panorámico estira
/// solo eso; la pantalla de carga, que se queda en la VRAM de la shell, se enseña en 4:3 aunque el nivel ya esté
/// cargado.
pub fn shows_scene(x: i32, y: i32) -> bool {
    let now = crate::psx::sys::vsync_count();
    let s = unsafe { &*addr_of!(SCENES) };
    s.iter().any(|e| e.0 == x && e.1 == y && now.wrapping_sub(e.2) <= 8)
}

pub fn on_overlay(level: bool) {
    let keep = std::env::var("MOH_SOFTRASTER").is_ok_and(|v| v == "1");
    SOFT_SKIP.store(level && crate::gfx::active() && !keep, Ordering::Relaxed);
}

pub fn set_nodraw(on: bool) {
    NODRAW.store(on, Ordering::Relaxed);
}

/// `MOH_NODRAW` (para probar): `1` no dibuja nunca; `100-200,300-400`, en esos retrazados. Se llama al empezar cada
/// retrazado `n`.
pub fn nodraw_test(n: u32) {
    static RANGES: std::sync::OnceLock<Vec<(u32, u32)>> = std::sync::OnceLock::new();
    let r = RANGES.get_or_init(|| {
        let Ok(v) = std::env::var("MOH_NODRAW") else { return Vec::new() };
        if v.trim() == "1" {
            return vec![(0, u32::MAX)];
        }
        v.split(',')
            .filter_map(|p| {
                let (a, b) = p.trim().split_once('-')?;
                Some((a.parse().ok()?, b.parse().ok()?))
            })
            .collect()
    });
    if !r.is_empty() {
        set_nodraw(r.iter().any(|&(a, b)| (a..=b).contains(&n)));
    }
}

/// Recorre la lista de paquetes desde `ot` y ejecuta cada uno.
#[no_mangle]
pub unsafe extern "C" fn DrawOTag(ot: *const u32) {
    let t0 = std::time::Instant::now();
    let g = gpu();
    crate::gfx::begin_draw();
    let mut p = ot;
    let mut guard = 0u32;
    // Lo 2D (para el panorámico): LEVEL dibuja su tabla desde la entrada 0x1FF (LEVEL2P, desde la 0x3FF, con 0x200 por
    // vista), y marcador, textos y mira cuelgan de la entrada 0 de cada vista. Lo que no es una de esas tablas
    // (pantallas de carga, una sola primitiva) es todo 2D.
    g.hud = true;
    g.ot_entry = None;
    let rec = crate::interp::frame_begin((g.ox, g.oy), (g.x1, g.y1, g.x2, g.y2), NODRAW.load(Ordering::Relaxed));
    loop {
        let tag = *p;
        let len = (tag >> 24) as usize;
        if len > 0 {
            g.gp0_block(p.add(1), len);
        } else if p <= ot {
            let d = (ot as usize - p as usize) / 4;
            if (ot as usize - p as usize) % 4 == 0 && d < 0x400 {
                g.hud = d % 0x200 == 0x1FF;
                g.ot_entry = Some(0x1FF - (d % 0x200) as u32);
                if g.ot_entry.is_some_and(|e| e < 2) {
                    flush_deferred();
                }
            }
        }
        let next = tag & OT_END;
        if next == OT_END {
            break;
        }
        p = next as usize as *const u32;
        guard += 1;
        if guard > 4_000_000 {
            crate::log!("gpu: tabla de ordenación sin fin en {ot:p}");
            break;
        }
    }
    flush_deferred();
    g.ot_entry = None;
    if rec {
        crate::interp::frame_end();
    }
    crate::fog::rotate();
    crate::light::rotate();
    crate::gfx::exact_rotate();
    crate::gfx::end_draw(true);
    after_draw();
    crate::psx::sys::add_raster(t0.elapsed());
}

/// Ejecuta un solo paquete.
#[no_mangle]
pub unsafe extern "C" fn DrawPrim(p: *const u32) {
    let len = (*p >> 24) as usize;
    crate::gfx::begin_draw();
    gpu().hud = true;
    gpu().gp0_block(p.add(1), len);
    crate::gfx::end_draw(false);
}

#[no_mangle]
pub unsafe extern "C" fn AddPrim(ot: *mut u32, p: *mut u32) {
    *p = (*p & 0xFF00_0000) | (*ot & OT_END);
    *ot = (*ot & 0xFF00_0000) | (p as u32 & OT_END);
}

fn tw_word(r: Option<&Rect>) -> u32 {
    match r {
        Some(r) => {
            let x = ((r.x as u32) & 0xFF) >> 3;
            let w = ((r.w as i32).wrapping_neg() as u32 & 0xFF) >> 3;
            let y = ((r.y as u32) & 0xFF) >> 3;
            let h = ((r.h as i32).wrapping_neg() as u32 & 0xFF) >> 3;
            0xE200_0000 | (y << 15) | (x << 10) | (h << 5) | w
        }
        None => 0,
    }
}

fn mode_word(dfe: i32, dtd: i32, tpage: i32) -> u32 {
    (if dtd != 0 { 0xE100_0200 } else { 0xE100_0000 }) | (if dfe != 0 { 0x400 } else { 0 }) | (tpage as u32 & 0x9FF)
}

fn area_word(cmd: u32, x: i32, y: i32) -> u32 {
    cmd | ((y.clamp(0, 511) as u32 & 0x3FF) << 10) | (x.clamp(0, 1023) as u32 & 0x3FF)
}

/// Arma las órdenes de un entorno de dibujo (SetDrawEnv2 del SDK) en `pk` y devuelve cuántas son.
unsafe fn build_draw_env(pk: *mut u32, e: &DrawEnv) -> usize {
    *pk.add(1) = area_word(0xE300_0000, e.clip.x as i32, e.clip.y as i32);
    *pk.add(2) = area_word(0xE400_0000, e.clip.x as i32 + e.clip.w as i32 - 1, e.clip.y as i32 + e.clip.h as i32 - 1);
    *pk.add(3) = 0xE500_0000 | ((e.ofs[1] as u32 & 0x7FF) << 11) | (e.ofs[0] as u32 & 0x7FF);
    *pk.add(4) = mode_word(e.dfe as i32, e.dtd as i32, e.tpage as i32);
    *pk.add(5) = tw_word(Some(&e.tw));
    *pk.add(6) = 0xE600_0000;
    let mut len = 7;
    if e.isbg != 0 {
        let (x, y) = (e.clip.x as u32 & 0x3FF, e.clip.y as u32 & 0x1FF);
        let (w, h) = ((e.clip.w as i32).clamp(0, 1023) as u32, (e.clip.h as i32).clamp(0, 511) as u32);
        // Relleno directo (sin área de dibujo ni desplazamiento): lo mismo que hace el SDK cuando puede.
        *pk.add(len) = 0x0200_0000 | ((e.b0 as u32) << 16) | ((e.g0 as u32) << 8) | e.r0 as u32;
        *pk.add(len + 1) = (y << 16) | x;
        *pk.add(len + 2) = (h << 16) | w;
        len += 3;
    }
    len - 1
}

#[no_mangle]
pub unsafe extern "C" fn SetDrawEnv(dr: *mut u32, env: *const DrawEnv) {
    let n = build_draw_env(dr, &*env);
    *(dr as *mut u8).add(3) = n as u8;
}

#[no_mangle]
pub unsafe extern "C" fn PutDrawEnv(env: *mut DrawEnv) -> *mut DrawEnv {
    let e = &mut *env;
    let pk = e.dr_env.as_mut_ptr();
    let n = build_draw_env(pk, e);
    *pk = (n as u32) << 24 | OT_END;
    // El relleno 0x02 trabaja en unidades de 16 píxeles; si el área no lo es, mejor exacto.
    let g = gpu();
    g.gp0_block(pk.add(1), 6);
    if e.isbg != 0 {
        fill(
            e.clip.x as i32,
            e.clip.y as i32,
            e.clip.w as i32,
            e.clip.h as i32,
            rgb15(e.r0 as i32, e.g0 as i32, e.b0 as i32),
        );
        crate::gfx::fill(
            e.clip.x as i32,
            e.clip.y as i32,
            e.clip.w as i32,
            e.clip.h as i32,
            e.r0 as u32 | (e.g0 as u32) << 8 | (e.b0 as u32) << 16,
        );
    }
    env
}

#[no_mangle]
pub unsafe extern "C" fn PutDispEnv(env: *mut DispEnv) -> *mut DispEnv {
    let e = &*env;
    let g = gpu();
    g.disp.x = e.disp.x as i32;
    g.disp.y = e.disp.y as i32;
    g.disp.w = e.disp.w as i32;
    // `disp.h` solo elige el modo (más de 256: entrelazado, 480 líneas); lo que se ve lo da `screen.h`, que a 0 son
    // las 240 líneas de la tele NTSC. La pantalla partida de LEVEL2P pide 120 y enseña las dos vistas, una debajo de la
    // otra.
    let lines = if e.screen.h != 0 { e.screen.h as i32 } else { 240 };
    g.disp.h = if e.disp.h > 256 { lines * 2 } else { lines };
    g.disp.rgb24 = e.isrgb24 != 0;
    env
}

#[no_mangle]
pub unsafe extern "C" fn SetDefDrawEnv(env: *mut DrawEnv, x: i32, y: i32, w: i32, h: i32) -> *mut DrawEnv {
    let e = &mut *env;
    e.clip = Rect { x: x as i16, y: y as i16, w: w as i16, h: h as i16 };
    e.ofs = [x as i16, y as i16];
    e.tw = Rect { x: 0, y: 0, w: 0, h: 0 };
    e.tpage = 0x0A;
    e.dtd = 1;
    e.dfe = (h < 289) as u8;
    e.isbg = 0;
    e.r0 = 0;
    e.g0 = 0;
    e.b0 = 0;
    env
}

#[no_mangle]
pub unsafe extern "C" fn SetDefDispEnv(env: *mut DispEnv, x: i32, y: i32, w: i32, h: i32) -> *mut DispEnv {
    let e = &mut *env;
    e.disp = Rect { x: x as i16, y: y as i16, w: w as i16, h: h as i16 };
    e.screen = Rect { x: 0, y: 0, w: 0, h: 0 };
    e.isinter = 0;
    e.isrgb24 = 0;
    env
}

#[no_mangle]
pub extern "C" fn GetTPage(tp: i32, abr: i32, x: i32, y: i32) -> u16 {
    (((tp & 3) << 7) | ((abr & 3) << 5) | ((y & 0x100) >> 4) | ((x & 0x3FF) >> 6) | ((y & 0x200) << 2)) as u16
}

#[no_mangle]
pub extern "C" fn GetClut(x: i32, y: i32) -> u16 {
    ((y << 6) | ((x >> 4) & 0x3F)) as u16
}

#[no_mangle]
pub unsafe extern "C" fn LoadClut(clut: *const u32, x: i32, y: i32) -> u16 {
    LoadImage(&Rect { x: x as i16, y: y as i16, w: 256, h: 1 }, clut);
    GetClut(x, y)
}

#[no_mangle]
pub unsafe extern "C" fn LoadClut2(clut: *const u32, x: i32, y: i32) -> u16 {
    LoadImage(&Rect { x: x as i16, y: y as i16, w: 16, h: 1 }, clut);
    GetClut(x, y)
}

// Primitivas: lo que hacen las macros de include/gpu.h, como funciones.
unsafe fn set_len_code(p: *mut u8, len: u8, code: u8) {
    *p.add(3) = len;
    *p.add(7) = code;
}

#[no_mangle]
pub unsafe extern "C" fn SetPolyF4(p: *mut u8) {
    set_len_code(p, 5, 0x28)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyFT4(p: *mut u8) {
    set_len_code(p, 9, 0x2C)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyG4(p: *mut u8) {
    set_len_code(p, 8, 0x38)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyGT4(p: *mut u8) {
    set_len_code(p, 12, 0x3C)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyF3(p: *mut u8) {
    set_len_code(p, 4, 0x20)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyFT3(p: *mut u8) {
    set_len_code(p, 7, 0x24)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyG3(p: *mut u8) {
    set_len_code(p, 6, 0x30)
}
#[no_mangle]
pub unsafe extern "C" fn SetPolyGT3(p: *mut u8) {
    set_len_code(p, 9, 0x34)
}
#[no_mangle]
pub unsafe extern "C" fn SetLineF2(p: *mut u8) {
    set_len_code(p, 3, 0x40)
}
#[no_mangle]
pub unsafe extern "C" fn SetLineG2(p: *mut u8) {
    set_len_code(p, 4, 0x50)
}
#[no_mangle]
pub unsafe extern "C" fn SetSprt(p: *mut u8) {
    set_len_code(p, 4, 0x64)
}
#[no_mangle]
pub unsafe extern "C" fn SetTile(p: *mut u8) {
    set_len_code(p, 3, 0x60)
}

#[no_mangle]
pub unsafe extern "C" fn SetSemiTrans(p: *mut u8, abe: i32) {
    if abe != 0 {
        *p.add(7) |= 2;
    } else {
        *p.add(7) &= !2;
    }
}

#[no_mangle]
pub unsafe extern "C" fn SetShadeTex(p: *mut u8, tge: i32) {
    if tge != 0 {
        *p.add(7) |= 1;
    } else {
        *p.add(7) &= !1;
    }
}

#[no_mangle]
pub unsafe extern "C" fn SetDrawTPage(p: *mut u32, dfe: i32, dtd: i32, tpage: i32) {
    *(p as *mut u8).add(3) = 1;
    *p.add(1) = mode_word(dfe, dtd, tpage);
}

#[no_mangle]
pub unsafe extern "C" fn SetDrawMode(p: *mut u32, dfe: i32, dtd: i32, tpage: i32, tw: *const Rect) {
    *(p as *mut u8).add(3) = 2;
    *p.add(1) = mode_word(dfe, dtd, tpage);
    *p.add(2) = tw_word(tw.as_ref());
}

#[no_mangle]
pub unsafe extern "C" fn SetTexWindow(p: *mut u32, tw: *const Rect) {
    *(p as *mut u8).add(3) = 2;
    *p.add(1) = tw_word(tw.as_ref());
    *p.add(2) = 0;
}

// ---------------------------------------------------------------------------------------------------------------
// TIM (el formato de imagen de la consola): OpenTIM/ReadTIM (libgpu) y GsGetTimInfo (libgs).

/// TIM_IMAGE de libgpu.
#[repr(C)]
pub struct TimImage {
    mode: u32,
    crect: *mut Rect,
    caddr: *mut u32,
    prect: *mut Rect,
    paddr: *mut u32,
}

static mut TIM_NEXT: *mut u32 = std::ptr::null_mut();

#[no_mangle]
pub unsafe extern "C" fn OpenTIM(addr: *mut u32) -> i32 {
    TIM_NEXT = addr;
    0
}

/// Lee la cabecera del TIM abierto; deja `TIM_NEXT` detrás. Devuelve `t`, o NULL si no es un TIM.
#[no_mangle]
pub unsafe extern "C" fn ReadTIM(t: *mut TimImage) -> *mut TimImage {
    let p = TIM_NEXT;
    if p.is_null() || *p != 0x10 {
        return std::ptr::null_mut();
    }
    let t_ = &mut *t;
    t_.mode = *p.add(1);
    let mut q = p.add(2);
    if t_.mode & 8 != 0 {
        let len = *q as usize / 4;
        t_.crect = q.add(1) as *mut Rect;
        t_.caddr = q.add(3);
        q = q.add(len);
    } else {
        t_.crect = std::ptr::null_mut();
        t_.caddr = std::ptr::null_mut();
    }
    let len = *q as usize / 4;
    t_.prect = q.add(1) as *mut Rect;
    t_.paddr = q.add(3);
    TIM_NEXT = q.add(len);
    t
}

/// GsIMAGE de libgs.
#[repr(C)]
pub struct GsImage {
    pmode: u32,
    px: i16,
    py: i16,
    pw: u16,
    ph: u16,
    pixel: *mut u32,
    cx: i16,
    cy: i16,
    cw: u16,
    ch: u16,
    clut: *mut u32,
}

/// `GsGetTimInfo(im, g)`: `im` apunta detrás de la palabra de identificación (a la de modo).
#[no_mangle]
pub unsafe extern "C" fn GsGetTimInfo(im: *mut u32, g: *mut GsImage) {
    let g = &mut *g;
    g.pmode = *im;
    let mut q = im.add(1);
    if g.pmode & 8 != 0 {
        let len = *q as usize / 4;
        let r = &*(q.add(1) as *const Rect);
        g.cx = r.x;
        g.cy = r.y;
        g.cw = r.w as u16;
        g.ch = r.h as u16;
        g.clut = q.add(3);
        q = q.add(len);
    }
    let r = &*(q.add(1) as *const Rect);
    g.px = r.x;
    g.py = r.y;
    g.pw = r.w as u16;
    g.ph = r.h as u16;
    g.pixel = q.add(3);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn flat_quad_fills_exactly() {
        unsafe {
            let g = gpu();
            g.x1 = 0;
            g.y1 = 0;
            g.x2 = 1023;
            g.y2 = 511;
            g.ox = 0;
            g.oy = 0;
            vram().fill(0);
            // F4 rojo de (10,10) a (20,20) (exclusivo por la derecha y por abajo).
            let cmd = [0x2800_00FFu32, (10 << 16) | 10, (10 << 16) | 20, (20 << 16) | 10, (20 << 16) | 20];
            g.gp0_block(cmd.as_ptr(), cmd.len());
            let n = vram().iter().filter(|&&p| p != 0).count();
            assert_eq!(n, 100);
            assert_eq!(vram()[10 * VRAM_W + 10], 0x1F);
            assert_eq!(vram()[20 * VRAM_W + 20], 0);
        }
    }
}

/// El plano cercano para lo que no recorta el juego: a esta fracción de H (la consola ya no sabía dividir por debajo
/// de H/2).
const NEAR_K: f32 = 0.5;

/// Recorta el triángulo `t` (vértices de la tarjeta y sus posiciones) contra el plano cercano z = H·NEAR_K en el
/// espacio de la cámara; los vértices nuevos, proyectados como el GTE (y desplazados `off`) y con uv, color y lo 3D
/// interpolados. Hasta dos triángulos.
fn near_clip(
    t: [(crate::gfx::Vert, crate::gfx::VPos); 3],
    off: (i32, i32),
) -> (Vec<crate::gfx::Vert>, Vec<crate::interp::V3>) {
    let zn = t[0].1.proj[0] * NEAR_K;
    let inside = |v: &(crate::gfx::Vert, crate::gfx::VPos)| v.1.cam[2] >= zn;
    let lerp = |a: f32, b: f32, k: f32| a + (b - a) * k;
    let cut = |a: &(crate::gfx::Vert, crate::gfx::VPos), b: &(crate::gfx::Vert, crate::gfx::VPos)| {
        let k = (zn - a.1.cam[2]) / (b.1.cam[2] - a.1.cam[2]);
        let c: [f32; 3] = std::array::from_fn(|i| lerp(a.1.cam[i], b.1.cam[i], k));
        let [h, ofx, ofy] = a.1.proj;
        let kx = if crate::gfx::wide() { 0.75 } else { 1.0 };
        let col = (0..3).fold(0u32, |acc, s| {
            let (ca, cb) = (((a.0.color >> (s * 8)) & 0xFF) as f32, ((b.0.color >> (s * 8)) & 0xFF) as f32);
            acc | ((lerp(ca, cb, k).round() as u32).min(255) << (s * 8))
        });
        let v = crate::gfx::Vert {
            x: ofx + c[0] * h / zn * kx + off.0 as f32,
            y: ofy + c[1] * h / zn + off.1 as f32,
            color: col,
            u: lerp(a.0.u, b.0.u, k),
            v: lerp(a.0.v, b.0.v, k),
            w: zn,
            c: std::array::from_fn(|i| lerp(a.0.c[i], b.0.c[i], k)),
        };
        // Lo 3D (fotogramas intermedios): el del vértice de dentro, con la posición interpolada.
        // En A, entre los mismos dos vértices (si son del mismo objeto; si no, sin emparejar).
        let (va, vb) = (a.1.v3, b.1.v3);
        let mut v3 = if inside(a) { va } else { vb };
        v3.c = std::array::from_fn(|i| lerp(va.c[i], vb.c[i], k));
        if va.frame == vb.frame && va.tag == vb.tag && va.kind == vb.kind {
            (v3.ord, v3.ord2, v3.k) = (va.ord, vb.ord, k);
        } else {
            (v3.ord, v3.ord2) = (u32::MAX, u32::MAX);
        }
        (v, v3)
    };
    let mut poly: Vec<(crate::gfx::Vert, crate::interp::V3)> = Vec::with_capacity(4);
    for i in 0..3 {
        let (a, b) = (&t[i], &t[(i + 1) % 3]);
        if inside(a) {
            poly.push((a.0, a.1.v3));
        }
        if inside(a) != inside(b) {
            poly.push(cut(a, b));
        }
    }
    let mut o = Vec::new();
    let mut o3 = Vec::new();
    for k in 1..poly.len().saturating_sub(1) {
        for j in [0, k, k + 1] {
            o.push(poly[j].0);
            o3.push(poly[j].1);
        }
    }
    (o, o3)
}
