//! El GTE (coprocesador 2 de la PS1) en software.
//!
//! include/gte.h, con PORT, convierte cada instrucción del juego en una de estas llamadas: `mtc2`/`mfc2` (registros
//! de datos), `ctc2`/`cfc2` (de control) y `cop2` (una orden, con el mismo inmediato de 25 bits que el original). Los
//! cálculos son de punto fijo, con las mismas saturaciones y banderas que el hardware, para que el juego vea los mismos
//! resultados (recorte, profundidad, colores).
//!
//! Registros de datos: 0-5 V0..V2, 6 RGBC, 7 OTZ, 8 IR0, 9-11 IR1..3, 12-15 SXY0..2/SXYP, 16-19 SZ0..3,
//! 20-22 RGB0..2, 23 RES1, 24 MAC0, 25-27 MAC1..3, 28 IRGB, 29 ORGB, 30 LZCS, 31 LZCR.
//! De control: 0-4 RT, 5-7 TR, 8-12 LLM, 13-15 BK, 16-20 LCM, 21-23 FC, 24 OFX, 25 OFY, 26 H, 27 DQA, 28 DQB,
//! 29 ZSF3, 30 ZSF4, 31 FLAG.

use std::cell::RefCell;

#[derive(Default, Clone)]
pub struct Gte {
    v: [[i16; 3]; 3],
    rgbc: [u8; 4],
    otz: u16,
    ir: [i16; 4],
    sxy: [(i16, i16); 3],
    sz: [u16; 4],
    rgb: [[u8; 4]; 3],
    res1: u32,
    mac: [i32; 4],
    lzcs: u32,
    lzcr: u32,
    rt: [[i16; 3]; 3],
    tr: [i32; 3],
    llm: [[i16; 3]; 3],
    bk: [i32; 3],
    lcm: [[i16; 3]; 3],
    fc: [i32; 3],
    ofx: i32,
    ofy: i32,
    h: u16,
    dqa: i16,
    dqb: i32,
    zsf3: i16,
    zsf4: i16,
    flag: u32,
}

thread_local! {
    static GTE: RefCell<Gte> = RefCell::new(Gte::default());
}

/// Para los savestates (savestate.rs).
pub fn save() -> Gte {
    GTE.with(|g| g.borrow().clone())
}

pub fn load(s: &Gte) {
    GTE.with(|g| *g.borrow_mut() = s.clone());
}

#[no_mangle]
pub extern "C" fn port_gte_mtc2(reg: u32, val: u32) {
    if (12..=15).contains(&reg) {
        crate::gfx::note_sxy_write(reg);
    }
    GTE.with(|g| g.borrow_mut().write_data(reg, val));
}
/// SWC2 de un registro SXY (12-14) a memoria: como `*dst = port_gte_mfc2(reg)`, y apunta dónde cae de verdad ese
/// vértice para que la GPU no tenga que adivinarlo por su posición entera (gfx::vert_exact).
///
/// # Safety
/// `dst` apunta a una palabra escribible.
#[no_mangle]
pub unsafe extern "C" fn port_gte_stsxy(dst: *mut u32, reg: u32) {
    let v = port_gte_mfc2(reg);
    dst.write_unaligned(v);
    crate::gfx::note_store(dst as usize, reg, v);
}
/// El C copió a `dst` la palabra de posición que guardó en `src` con `port_gte_stsxy`: la posición exacta va con ella.
#[no_mangle]
pub extern "C" fn port_gte_sxy_moved(dst: *mut u32, src: *const u32) {
    crate::gfx::note_moved(dst as usize, src as usize);
}
#[no_mangle]
pub extern "C" fn port_gte_mfc2(reg: u32) -> u32 {
    GTE.with(|g| g.borrow().read_data(reg))
}
#[no_mangle]
pub extern "C" fn port_gte_ctc2(reg: u32, val: u32) {
    GTE.with(|g| g.borrow_mut().write_ctrl(reg, val));
}
#[no_mangle]
pub extern "C" fn port_gte_cfc2(reg: u32) -> u32 {
    GTE.with(|g| g.borrow().read_ctrl(reg))
}
#[no_mangle]
pub extern "C" fn port_gte_cmd(op: u32) {
    GTE.with(|g| g.borrow_mut().command(op));
}

/// Acceso al GTE desde Rust (libgte en psx/, el dibujo reescrito).
#[allow(dead_code)]
pub fn with<R>(f: impl FnOnce(&mut Gte) -> R) -> R {
    GTE.with(|g| f(&mut g.borrow_mut()))
}

fn lo(v: u32) -> i16 {
    v as u16 as i16
}
fn hi(v: u32) -> i16 {
    (v >> 16) as u16 as i16
}
fn pack(a: i16, b: i16) -> u32 {
    (a as u16 as u32) | ((b as u16 as u32) << 16)
}

/// Tabla de la división (UNR) del hardware.
fn unr(i: usize) -> u32 {
    let v = ((0x40000 / (i as i32 + 0x100) + 1) / 2 - 0x101).max(0);
    v as u32
}

impl Gte {
    pub fn read_data(&self, r: u32) -> u32 {
        match r {
            0 | 2 | 4 => pack(self.v[r as usize / 2][0], self.v[r as usize / 2][1]),
            1 | 3 | 5 => self.v[r as usize / 2][2] as i32 as u32,
            6 => u32::from_le_bytes(self.rgbc),
            7 => self.otz as u32,
            8..=11 => self.ir[r as usize - 8] as i32 as u32,
            12..=14 => {
                let (x, y) = self.sxy[r as usize - 12];
                pack(x, y)
            }
            15 => pack(self.sxy[2].0, self.sxy[2].1),
            16..=19 => self.sz[r as usize - 16] as u32,
            20..=22 => u32::from_le_bytes(self.rgb[r as usize - 20]),
            23 => self.res1,
            24..=27 => self.mac[r as usize - 24] as u32,
            28 | 29 => {
                let c = |v: i16| ((v as i32 >> 7).clamp(0, 0x1F)) as u32;
                c(self.ir[1]) | (c(self.ir[2]) << 5) | (c(self.ir[3]) << 10)
            }
            30 => self.lzcs,
            31 => self.lzcr,
            _ => 0,
        }
    }

    pub fn write_data(&mut self, r: u32, v: u32) {
        match r {
            0 | 2 | 4 => {
                let i = r as usize / 2;
                self.v[i][0] = lo(v);
                self.v[i][1] = hi(v);
            }
            1 | 3 | 5 => self.v[r as usize / 2][2] = lo(v),
            6 => self.rgbc = v.to_le_bytes(),
            7 => self.otz = v as u16,
            8..=11 => self.ir[r as usize - 8] = lo(v),
            12..=14 => self.sxy[r as usize - 12] = (lo(v), hi(v)),
            15 => {
                self.sxy[0] = self.sxy[1];
                self.sxy[1] = self.sxy[2];
                self.sxy[2] = (lo(v), hi(v));
            }
            16..=19 => self.sz[r as usize - 16] = v as u16,
            20..=22 => self.rgb[r as usize - 20] = v.to_le_bytes(),
            23 => self.res1 = v,
            24..=27 => self.mac[r as usize - 24] = v as i32,
            28 => {
                self.ir[1] = ((v & 0x1F) << 7) as i16;
                self.ir[2] = (((v >> 5) & 0x1F) << 7) as i16;
                self.ir[3] = (((v >> 10) & 0x1F) << 7) as i16;
            }
            29 => {}
            30 => {
                self.lzcs = v;
                let x = if (v as i32) < 0 { !v } else { v };
                self.lzcr = x.leading_zeros();
            }
            _ => {}
        }
    }

    fn mat_read(m: &[[i16; 3]; 3], r: u32) -> u32 {
        // Cinco palabras: 11/12, 13/21, 22/23, 31/32, 33.
        let f: Vec<i16> = m.iter().flatten().copied().collect();
        match r {
            0 => pack(f[0], f[1]),
            1 => pack(f[2], f[3]),
            2 => pack(f[4], f[5]),
            3 => pack(f[6], f[7]),
            _ => f[8] as i32 as u32,
        }
    }

    fn mat_write(m: &mut [[i16; 3]; 3], r: u32, v: u32) {
        let mut f: Vec<i16> = m.iter().flatten().copied().collect();
        match r {
            0 => (f[0], f[1]) = (lo(v), hi(v)),
            1 => (f[2], f[3]) = (lo(v), hi(v)),
            2 => (f[4], f[5]) = (lo(v), hi(v)),
            3 => (f[6], f[7]) = (lo(v), hi(v)),
            _ => f[8] = lo(v),
        }
        for (i, x) in f.into_iter().enumerate() {
            m[i / 3][i % 3] = x;
        }
    }

    /// Dónde cae `v` en el espacio de la cámara (la rotación y la traslación cargadas), en unidades del mundo, y la
    /// distancia de proyección H. Solo para mirar: no toca ningún registro.
    pub fn camera(&self, v: [i16; 3]) -> ([f64; 3], f64) {
        let c = std::array::from_fn(|i| {
            let s = ((self.tr[i] as i64) << 12)
                + self.rt[i][0] as i64 * v[0] as i64
                + self.rt[i][1] as i64 * v[1] as i64
                + self.rt[i][2] as i64 * v[2] as i64;
            s as f64 / 4096.0
        });
        (c, self.h as f64)
    }

    pub fn read_ctrl(&self, r: u32) -> u32 {
        match r {
            0..=4 => Self::mat_read(&self.rt, r),
            5..=7 => self.tr[r as usize - 5] as u32,
            8..=12 => Self::mat_read(&self.llm, r - 8),
            13..=15 => self.bk[r as usize - 13] as u32,
            16..=20 => Self::mat_read(&self.lcm, r - 16),
            21..=23 => self.fc[r as usize - 21] as u32,
            24 => self.ofx as u32,
            25 => self.ofy as u32,
            26 => self.h as i16 as i32 as u32, // el hardware lo lee con signo
            27 => self.dqa as i32 as u32,
            28 => self.dqb as u32,
            29 => self.zsf3 as i32 as u32,
            30 => self.zsf4 as i32 as u32,
            _ => self.flag,
        }
    }

    pub fn write_ctrl(&mut self, r: u32, v: u32) {
        match r {
            0..=4 => Self::mat_write(&mut self.rt, r, v),
            5..=7 => self.tr[r as usize - 5] = v as i32,
            8..=12 => Self::mat_write(&mut self.llm, r - 8, v),
            13..=15 => self.bk[r as usize - 13] = v as i32,
            16..=20 => Self::mat_write(&mut self.lcm, r - 16, v),
            21..=23 => self.fc[r as usize - 21] = v as i32,
            24 => self.ofx = v as i32,
            25 => self.ofy = v as i32,
            26 => self.h = v as u16,
            27 => self.dqa = v as i16,
            28 => self.dqb = v as i32,
            29 => self.zsf3 = v as i16,
            30 => self.zsf4 = v as i16,
            _ => {
                self.flag = v & 0x7FFF_F000;
                self.update_flag_error();
            }
        }
    }

    fn update_flag_error(&mut self) {
        if self.flag & 0x7F87_E000 != 0 {
            self.flag |= 0x8000_0000;
        } else {
            self.flag &= !0x8000_0000;
        }
    }

    // --- Saturaciones y banderas ---

    /// Comprueba el desbordamiento de 44 bits de MACi (i = 1..3) y devuelve el valor recortado a 44 bits.
    fn a(&mut self, i: usize, v: i64) -> i64 {
        if v > (1i64 << 43) - 1 {
            self.flag |= 1 << (31 - i);
        } else if v < -(1i64 << 43) {
            self.flag |= 1 << (28 - i);
        }
        (v << 20) >> 20
    }

    fn set_mac(&mut self, i: usize, v: i64, shift: u32) -> i64 {
        let v = self.a(i, v);
        self.mac[i] = (v >> shift) as i32;
        v
    }

    fn set_ir(&mut self, i: usize, v: i32, lm: bool) {
        let min = if lm { 0 } else { -0x8000 };
        let c = v.clamp(min, 0x7FFF);
        if c != v {
            self.flag |= 1 << (25 - i);
        }
        self.ir[i] = c as i16;
    }

    fn mac_to_ir(&mut self, lm: bool) {
        for i in 1..=3 {
            self.set_ir(i, self.mac[i], lm);
        }
    }

    fn set_mac0(&mut self, v: i64) {
        if v > 0x7FFF_FFFF {
            self.flag |= 1 << 16;
        } else if v < -0x8000_0000 {
            self.flag |= 1 << 15;
        }
        self.mac[0] = v as i32;
    }

    fn push_sz(&mut self, v: i64) {
        let c = v.clamp(0, 0xFFFF);
        if c != v {
            self.flag |= 1 << 18;
        }
        self.sz = [self.sz[1], self.sz[2], self.sz[3], c as u16];
    }

    fn push_sxy(&mut self, x: i64, y: i64) {
        let cx = x.clamp(-0x400, 0x3FF);
        if cx != x {
            self.flag |= 1 << 14;
        }
        let cy = y.clamp(-0x400, 0x3FF);
        if cy != y {
            self.flag |= 1 << 13;
        }
        self.sxy = [self.sxy[1], self.sxy[2], (cx as i16, cy as i16)];
    }

    fn push_color(&mut self) {
        let mut c = [0u8; 4];
        for i in 0..3 {
            let v = self.mac[i + 1] >> 4;
            let cl = v.clamp(0, 0xFF);
            if cl != v {
                self.flag |= 1 << (21 - i);
            }
            c[i] = cl as u8;
        }
        c[3] = self.rgbc[3];
        self.rgb = [self.rgb[1], self.rgb[2], c];
    }

    /// La división H / SZ3 del hardware (tabla UNR), saturada a 0x1FFFF.
    fn divide(&mut self) -> i64 {
        let h = self.h as u32;
        let sz3 = self.sz[3] as u32;
        if h < sz3 * 2 {
            let z = (sz3 as u16).leading_zeros();
            let n = (h << z) as u64;
            let mut d = (sz3 << z) as u64;
            let u = unr(((d as i64 - 0x7FC0) >> 7) as usize) as u64 + 0x101;
            d = (0x200_0080u64.wrapping_sub(d * u)) >> 8;
            d = (0x80 + d * u) >> 8;
            (((n * d + 0x8000) >> 16) as i64).min(0x1FFFF)
        } else {
            self.flag |= 1 << 17;
            0x1FFFF
        }
    }

    // --- Órdenes ---

    pub fn command(&mut self, op: u32) {
        self.flag = 0;
        let sf = (op >> 19) & 1 != 0;
        let shift = if sf { 12 } else { 0 };
        let lm = (op >> 10) & 1 != 0;
        match op & 0x3F {
            0x01 => self.rtp(0, shift, lm, true),
            0x06 => self.nclip(),
            0x0C => self.op(shift, lm),
            0x10 => self.dpcs(shift, lm, false),
            0x11 => self.intpl(shift, lm),
            0x12 => self.mvmva(op, shift, lm),
            0x13 => self.nc(0, shift, lm, Light::Depth),
            0x14 => self.cdp(shift, lm),
            0x16 => (0..3).for_each(|i| self.nc(i, shift, lm, Light::Depth)),
            0x1B => self.nc(0, shift, lm, Light::Color),
            0x1C => self.cc(shift, lm),
            0x1E => self.nc(0, shift, lm, Light::Plain),
            0x20 => (0..3).for_each(|i| self.nc(i, shift, lm, Light::Plain)),
            0x28 => self.sqr(shift, lm),
            0x29 => self.dcpl(shift, lm),
            0x2A => {
                let inp = self.rgb;
                (0..3).for_each(|_| self.dpcs(shift, lm, true));
                self.note_fog(inp);
            }
            0x2D => self.avsz(3),
            0x2E => self.avsz(4),
            0x30 => {
                self.rtp(0, shift, lm, false);
                self.rtp(1, shift, lm, false);
                self.rtp(2, shift, lm, true);
            }
            0x3D => self.gp(shift, lm, false),
            0x3E => self.gp(shift, lm, true),
            0x3F => (0..3).for_each(|i| self.nc(i, shift, lm, Light::Color)),
            _ => crate::log!("GTE: orden desconocida {op:#09x}"),
        }
        self.update_flag_error();
    }

    /// RTPS/RTPT: un vértice por la matriz de rotación y la traslación, y su proyección.
    fn rtp(&mut self, n: usize, shift: u32, lm: bool, last: bool) {
        let v = self.v[n].map(|x| x as i64);
        let mut cam = [0i64; 3];
        for i in 0..3 {
            let s = ((self.tr[i] as i64) << 12)
                + self.rt[i][0] as i64 * v[0]
                + self.rt[i][1] as i64 * v[1]
                + self.rt[i][2] as i64 * v[2];
            cam[i] = self.set_mac(i + 1, s, shift);
        }
        let z_unshifted = cam[2];
        self.set_ir(1, self.mac[1], lm);
        self.set_ir(2, self.mac[2], lm);
        // IR3: la bandera se mira con el valor desplazado 12 siempre (rareza del hardware).
        let ir3 = self.mac[3].clamp(if lm { 0 } else { -0x8000 }, 0x7FFF);
        let chk = z_unshifted >> 12;
        if chk != chk.clamp(-0x8000, 0x7FFF) {
            self.flag |= 1 << 22;
        }
        self.ir[3] = ir3 as i16;
        self.push_sz(z_unshifted >> 12);
        let div = self.divide();
        // Panorámico (gfx.rs): la X, a 3/4 de la distancia al centro.
        let px = if crate::gfx::wide() { div * self.ir[1] as i64 * 3 / 4 } else { div * self.ir[1] as i64 };
        let (fx, fy) = (px + self.ofx as i64, div * self.ir[2] as i64 + self.ofy as i64);
        let (x, y) = (fx >> 16, fy >> 16);
        self.push_sxy(x, y);
        // La posición con sus 16 bits de fracción, para el renderizador por GPU (no cambia nada de lo que ve el juego).
        // Si el GTE lo recortó (fuera de ±1024) o no supo dividir (más cerca que H/2), la proyección de verdad, para
        // que esos polígonos, los más cercanos, también vayan con corrección de perspectiva.
        let (sx, sy) = self.sxy[2];
        let key = pack(sx, sy);
        let w = z_unshifted as f64 / 4096.0;
        let v3 = crate::interp::note_vertex(
            cam.map(|c| c as f64 / 4096.0),
            self.h as f64,
            self.ofx as f64 / 65536.0,
            self.ofy as f64 / 65536.0,
        );
        // Para el recorte cercano de la tarjeta: la posición en el espacio de la cámara, en las unidades de `w`.
        let camw = cam.map(|c| (c as f64 / 4096.0) as f32);
        let proj = [self.h as f32, (self.ofx as f64 / 65536.0) as f32, (self.ofy as f64 / 65536.0) as f32];
        if sx as i64 == x && sy as i64 == y && (self.h as u32) < self.sz[3] as u32 * 2 {
            crate::gfx::note_sxy(key, fx as f64 / 65536.0, fy as f64 / 65536.0, w, self.h as f32, false, v3);
            crate::gfx::note_last((fx as f64 / 65536.0) as f32, (fy as f64 / 65536.0) as f32, w as f32, v3, camw, proj);
        } else if z_unshifted > 0 {
            let k = self.h as f64 / z_unshifted as f64;
            let kx = if crate::gfx::wide() { k * 0.75 } else { k };
            let tx = self.ofx as f64 / 65536.0 + cam[0] as f64 * kx;
            let ty = self.ofy as f64 / 65536.0 + cam[1] as f64 * k;
            crate::gfx::note_sxy(key, tx, ty, w, self.h as f32, true, v3);
            crate::gfx::note_last(tx as f32, ty as f32, w as f32, v3, camw, proj);
        } else {
            crate::gfx::note_last(0.0, 0.0, w as f32, v3, camw, proj);
        }
        if last {
            let m0 = div * self.dqa as i64 + self.dqb as i64;
            self.set_mac0(m0);
            let ir0 = m0 >> 12;
            let c = ir0.clamp(0, 0x1000);
            if c != ir0 {
                self.flag |= 1 << 12;
            }
            self.ir[0] = c as i16;
        }
    }

    fn nclip(&mut self) {
        let [(x0, y0), (x1, y1), (x2, y2)] = self.sxy.map(|(x, y)| (x as i64, y as i64));
        self.set_mac0(x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
    }

    fn op(&mut self, shift: u32, lm: bool) {
        let d = [self.rt[0][0] as i64, self.rt[1][1] as i64, self.rt[2][2] as i64];
        let ir = [self.ir[1] as i64, self.ir[2] as i64, self.ir[3] as i64];
        self.set_mac(1, ir[2] * d[1] - ir[1] * d[2], shift);
        self.set_mac(2, ir[0] * d[2] - ir[2] * d[0], shift);
        self.set_mac(3, ir[1] * d[0] - ir[0] * d[1], shift);
        self.mac_to_ir(lm);
    }

    fn sqr(&mut self, shift: u32, lm: bool) {
        for i in 1..=3 {
            let x = self.ir[i] as i64;
            self.set_mac(i, x * x, shift);
        }
        self.mac_to_ir(lm);
    }

    fn avsz(&mut self, n: usize) {
        let (zsf, sum) = if n == 3 {
            (self.zsf3 as i64, self.sz[1] as i64 + self.sz[2] as i64 + self.sz[3] as i64)
        } else {
            (self.zsf4 as i64, self.sz.iter().map(|&z| z as i64).sum())
        };
        let m0 = zsf * sum;
        self.set_mac0(m0);
        let otz = m0 >> 12;
        let c = otz.clamp(0, 0xFFFF);
        if c != otz {
            self.flag |= 1 << 18;
        }
        self.otz = c as u16;
    }

    /// MVMVA: matriz (RT, LLM, LCM) por vector (V0..V2, IR) más traslación (TR, BK, FC o nada).
    fn mvmva(&mut self, op: u32, shift: u32, lm: bool) {
        let mx = (op >> 17) & 3;
        let vsel = (op >> 15) & 3;
        let cv = (op >> 13) & 3;
        let m: [[i64; 3]; 3] = match mx {
            0 => self.rt.map(|r| r.map(|x| x as i64)),
            1 => self.llm.map(|r| r.map(|x| x as i64)),
            2 => self.lcm.map(|r| r.map(|x| x as i64)),
            _ => {
                // Matriz «basura» del hardware.
                let r = -((self.rgbc[0] as i64) << 4);
                [
                    [r, (self.rgbc[0] as i64) << 4, self.ir[0] as i64],
                    [self.rt[0][2] as i64; 3],
                    [self.rt[1][1] as i64; 3],
                ]
            }
        };
        let v: [i64; 3] = match vsel {
            3 => [self.ir[1] as i64, self.ir[2] as i64, self.ir[3] as i64],
            n => self.v[n as usize].map(|x| x as i64),
        };
        let t: [i64; 3] = match cv {
            0 => self.tr.map(|x| x as i64),
            1 => self.bk.map(|x| x as i64),
            2 => self.fc.map(|x| x as i64),
            _ => [0; 3],
        };
        for i in 0..3 {
            if cv == 2 {
                // Con FC, el hardware calcula mal: solo cuentan las dos últimas columnas (la primera da banderas).
                let first = (t[i] << 12) + m[i][0] * v[0];
                self.a(i + 1, first);
                let s = m[i][1] * v[1] + m[i][2] * v[2];
                self.set_mac(i + 1, s, shift);
            } else {
                let s = (t[i] << 12) + m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
                self.set_mac(i + 1, s, shift);
            }
        }
        self.mac_to_ir(lm);
    }

    /// La interpolación hacia el color lejano (FC) con IR0, desde lo que haya en MAC1..3 (sin desplazar).
    fn interpolate(&mut self, mac: [i64; 3], shift: u32, lm: bool) {
        for i in 0..3 {
            let d = ((self.fc[i] as i64) << 12) - mac[i];
            let d = self.a(i + 1, d) >> shift;
            self.set_ir(i + 1, d as i32, false);
        }
        for i in 0..3 {
            let s = self.ir[i + 1] as i64 * self.ir[0] as i64 + mac[i];
            self.set_mac(i + 1, s, shift);
        }
        self.mac_to_ir(lm);
    }

    /// Para la niebla por píxel (fog.rs): DPCT ha nublado los tres colores `inp` del triángulo proyectado (los de la
    /// FIFO, con los SXY en el mismo orden) con la curva del GTE, la de RTPS (IR0 = (DQA · H / SZ · 2¹⁶ + DQB) / 2¹²).
    fn note_fog(&self, inp: [[u8; 4]; 3]) {
        if !crate::fog::on() {
            return;
        }
        let curve = crate::fog::Curve {
            a: self.dqb as f32 / 16_777_216.0,
            b: self.dqa as f32 * self.h as f32 / 256.0,
            c: 0.0,
            color: (0..3).fold(0, |acc, i| acc | (((self.fc[i] >> 4).clamp(0, 255) as u32) << (i * 8))),
        };
        let rgb = |c: [u8; 4]| c[0] as u32 | (c[1] as u32) << 8 | (c[2] as u32) << 16;
        for i in 0..3 {
            crate::fog::note(pack(self.sxy[i].0, self.sxy[i].1), rgb(self.rgb[i]), rgb(inp[i]), curve);
        }
    }

    fn dpcs(&mut self, shift: u32, lm: bool, from_fifo: bool) {
        let c = if from_fifo { self.rgb[0] } else { self.rgbc };
        let mac = [(c[0] as i64) << 16, (c[1] as i64) << 16, (c[2] as i64) << 16];
        self.interpolate(mac, shift, lm);
        self.push_color();
    }

    fn intpl(&mut self, shift: u32, lm: bool) {
        let mac = [(self.ir[1] as i64) << 12, (self.ir[2] as i64) << 12, (self.ir[3] as i64) << 12];
        self.interpolate(mac, shift, lm);
        self.push_color();
    }

    fn dcpl(&mut self, shift: u32, lm: bool) {
        let mac = [
            ((self.rgbc[0] as i64) * self.ir[1] as i64) << 4,
            ((self.rgbc[1] as i64) * self.ir[2] as i64) << 4,
            ((self.rgbc[2] as i64) * self.ir[3] as i64) << 4,
        ];
        self.interpolate(mac, shift, lm);
        self.push_color();
    }

    fn gp(&mut self, shift: u32, lm: bool, add: bool) {
        for i in 1..=3 {
            let base = if add { (self.mac[i] as i64) << shift } else { 0 };
            let s = base + self.ir[0] as i64 * self.ir[i] as i64;
            self.set_mac(i, s, shift);
        }
        self.mac_to_ir(lm);
        self.push_color();
    }

    /// Luz: [IR] = LLM · V.
    fn light(&mut self, n: usize, shift: u32, lm: bool) {
        let v = self.v[n].map(|x| x as i64);
        for i in 0..3 {
            let s = self.llm[i][0] as i64 * v[0] + self.llm[i][1] as i64 * v[1] + self.llm[i][2] as i64 * v[2];
            self.set_mac(i + 1, s, shift);
        }
        self.mac_to_ir(lm);
    }

    /// Color de la luz: [IR] = BK + LCM · IR.
    fn light_color(&mut self, shift: u32, lm: bool) {
        let ir = [self.ir[1] as i64, self.ir[2] as i64, self.ir[3] as i64];
        for i in 0..3 {
            let s = ((self.bk[i] as i64) << 12)
                + self.lcm[i][0] as i64 * ir[0]
                + self.lcm[i][1] as i64 * ir[1]
                + self.lcm[i][2] as i64 * ir[2];
            self.set_mac(i + 1, s, shift);
        }
        self.mac_to_ir(lm);
    }

    /// NCS/NCT (Plain), NCCS/NCCT (Color), NCDS/NCDT (Depth) sobre el vértice `n`.
    fn nc(&mut self, n: usize, shift: u32, lm: bool, kind: Light) {
        self.light(n, shift, lm);
        self.light_color(shift, lm);
        self.finish(shift, lm, kind);
    }

    fn cc(&mut self, shift: u32, lm: bool) {
        self.light_color(shift, lm);
        self.finish(shift, lm, Light::Color);
    }

    fn cdp(&mut self, shift: u32, lm: bool) {
        self.light_color(shift, lm);
        self.finish(shift, lm, Light::Depth);
    }

    fn finish(&mut self, shift: u32, lm: bool, kind: Light) {
        match kind {
            Light::Plain => {}
            Light::Color => {
                for i in 0..3 {
                    let s = ((self.rgbc[i] as i64) * self.ir[i + 1] as i64) << 4;
                    self.set_mac(i + 1, s, shift);
                }
                self.mac_to_ir(lm);
            }
            Light::Depth => {
                let mac = [
                    ((self.rgbc[0] as i64) * self.ir[1] as i64) << 4,
                    ((self.rgbc[1] as i64) * self.ir[2] as i64) << 4,
                    ((self.rgbc[2] as i64) * self.ir[3] as i64) << 4,
                ];
                self.interpolate(mac, shift, lm);
            }
        }
        self.push_color();
    }
}

#[derive(Clone, Copy)]
enum Light {
    Plain,
    Color,
    Depth,
}

#[cfg(test)]
mod tests {
    use super::*;

    /// RTPS con la identidad (4096 = 1.0), traslación (0, 0, 1000) y H = 1000: el punto (100, 50, 0) cae a 100, 50
    /// del centro de la pantalla.
    #[test]
    fn rtps_identity() {
        let mut g = Gte::default();
        g.write_ctrl(0, 0x1000); // RT11 = 1.0, RT12 = 0
        g.write_ctrl(2, 0x1000); // RT22 = 1.0
        g.write_ctrl(4, 0x1000); // RT33 = 1.0
        g.write_ctrl(7, 1000); // TRZ
        g.write_ctrl(24, 160 << 16); // OFX
        g.write_ctrl(25, 120 << 16); // OFY
        g.write_ctrl(26, 1000); // H
        g.write_data(0, pack(100, 50));
        g.write_data(1, 0);
        g.command(0x0180001);
        let sxy = g.read_data(14);
        assert_eq!((lo(sxy), hi(sxy)), (260, 170));
        assert_eq!(g.read_data(19), 1000);
        assert_eq!(g.read_ctrl(31) & 0x8000_0000, 0);
    }

    #[test]
    fn sqr_and_nclip() {
        let mut g = Gte::default();
        g.write_data(9, 3);
        g.write_data(10, (-4i32) as u32);
        g.write_data(11, 5);
        g.command(0x0A00428); // SQR, sf = 0
        assert_eq!([g.read_data(25), g.read_data(26), g.read_data(27)], [9, 16, 25]);
        g.write_data(12, pack(0, 0));
        g.write_data(13, pack(10, 0));
        g.write_data(14, pack(0, 10));
        g.command(0x1400006);
        assert_eq!(g.read_data(24) as i32, 100);
    }

    #[test]
    fn lzc() {
        let mut g = Gte::default();
        g.write_data(30, 1);
        assert_eq!(g.read_data(31), 31);
        g.write_data(30, 0xFFFF_FFFF);
        assert_eq!(g.read_data(31), 32);
    }
}
