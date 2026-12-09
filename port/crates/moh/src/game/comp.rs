//! Polígonos de los compartimentos: Compartment_DrawPolys y sus ayudantes (CompTri_Project, CompTri_Shade,
//! Comp_BoxOverlap, Tri_Subdivide, Tri_SubdivideMulti y Tri_Emit), de src/main/comp_draw.h.
//!
//! Por cada nodo visible (g_VisNodes, del último al primero) y cada triángulo suyo: lo proyecta (RTPT), lo descarta si
//! está de espaldas, fuera de la pantalla o fuera del alcance de la tabla de ordenación, toma sus colores (los animados
//! de la escena, la luz dinámica de una explosión), le pone niebla y lo manda como POLY_GT3; los que tienen algún vértice
//! demasiado cerca de la cámara se parten antes en triángulos más pequeños. Las proyecciones y la niebla pasan por el GTE
//! en software, con las mismas órdenes que el asm, para que salgan los mismos números.
//!
//! El asm guardaba su estado en el scratchpad (DrawScratch, game_80010000.c); nadie más lo leía, así que aquí va en una
//! estructura normal y la partición usa la pila de Rust.

use crate::psx::gte;

// Órdenes del GTE (game_80010000.c).
const RTPS: u32 = 0x0180001;
const RTPT: u32 = 0x0280030;
const NCLIP: u32 = 0x1400006;
const DPCS: u32 = 0x0780010;
const SQR0: u32 = 0x0A00428;

// Campos de los datos (src/level/level.h).
const SCENE_FOG_DIST: usize = 204; // Scene.fogDist (u16)
const SCENE_ANIM_COLORS: usize = 216; // Scene.animColors y, detrás, animColorTab (20 bytes por color, el color en +12)
const CTX_VIEW_W: usize = 0x2208; // DrawCtx.viewW
const CTX_VIEW_H: usize = 0x220C;
const RO_DEF: usize = 0x8; // RenderObj.def
const RO_VERTS: usize = 0x2C; // RenderObj: vértices del compartimento (8 bytes cada uno)
const DEF_TSP_COLORS: usize = 0x18; // ObjDef.tspColors
const NODE_NUM_FACES: usize = 0xC; // TspNode.numFaces
const NODE_FACES: usize = 0x18; // TspNode.child[0]: en una hoja, sus triángulos
const OBJ_POS: usize = 0x20C; // Obj.pos (16.16)

const PRIM_SIZE: usize = 40; // POLY_GT3
/// Espacio que tiene que quedar en el búfer de primitivas para seguir con otro triángulo (16 primitivas).
const PRIM_MARGIN: usize = 640;

/// Un triángulo de un nodo (16 bytes).
#[repr(C)]
#[derive(Clone, Copy)]
struct CompPoly {
    v01: u32,
    v2: u16,
    /// Las uv del vértice 0 (el asm las pone donde POLY_GT3 lleva el uv0).
    uv0: u16,
    /// Bajo: la CLUT; alto: las uv del vértice 1.
    clut_uv1: u32,
    /// Bits 0–11, la página de textura; 0x4000, semitransparente; alto, las uv del vértice 2.
    tpage_uv2: u32,
}

impl CompPoly {
    fn verts(&self) -> [usize; 3] {
        [(self.v01 & 0xFFFF) as usize, (self.v01 >> 16) as usize, self.v2 as usize]
    }
}

/// Un vértice del compartimento: x, y, z y relleno.
type Vert = [i16; 4];
/// Un vértice de la partición: posición, profundidad proyectada, SXY, uv, color y, si se sabe, su posición exacta.
type SubVert = ([i16; 3], u16, u32, u32, u32, Option<crate::gfx::VPos>);

/// Un triángulo de la partición (SubTri de game_80010000.c): posición, profundidad proyectada, posición en pantalla,
/// textura (uv en los 16 bits bajos; en el 0, la CLUT arriba; en el 1, la página) y color (en el 0, el código arriba).
#[derive(Clone, Copy, Default)]
struct SubTri {
    pos: [[i16; 3]; 3],
    sz: [u16; 3],
    sxy: [u32; 3],
    tex: [u32; 3],
    rgb: [u32; 3],
    /// Con el recorte cercano: dónde caen de verdad los vértices (`gfx::exact`).
    ex: Option<[crate::gfx::VPos; 3]>,
}

/// Los datos de un overlay que lee el dibujo.
pub struct Data {
    draw_ctx: *const u8,
    dyn_light: *const u8,
    dyn_light_on: *const i32,
    vis_nodes: *const *const u8,
    num_vis_nodes: *const i32,
    tsp_near_z: *const u32,
    tsp_subdiv: *const i32,
    p_scene: *const *const u8,
    p_dyn_light_obj: *const *const u8,
}

mod level {
    extern "C" {
        pub static level__g_DrawCtx: u8;
        pub static level__g_DynLight: u8;
        pub static level__g_DynLightOn: i32;
        pub static level__g_VisNodes: *const u8;
        pub static level__g_NumVisNodes: i32;
        pub static level__g_TspNearZ: u32;
        pub static level__g_TspSubdiv: i32;
        pub static level__g_pScene: *const u8;
        pub static level__g_pDynLightObj: *const u8;
        pub static level2p__g_DrawCtx: u8;
        pub static level2p__g_DynLight: u8;
        pub static level2p__g_DynLightOn: i32;
        pub static level2p__g_VisNodes: *const u8;
        pub static level2p__g_NumVisNodes: i32;
        pub static level2p__g_TspNearZ: u32;
        pub static level2p__g_TspSubdiv: i32;
        pub static level2p__g_pScene: *const u8;
        pub static level2p__g_pDynLightObj: *const u8;
    }
}

fn data_level() -> Data {
    use level::*;
    Data {
        draw_ctx: &raw const level__g_DrawCtx,
        dyn_light: &raw const level__g_DynLight,
        dyn_light_on: &raw const level__g_DynLightOn,
        vis_nodes: &raw const level__g_VisNodes,
        num_vis_nodes: &raw const level__g_NumVisNodes,
        tsp_near_z: &raw const level__g_TspNearZ,
        tsp_subdiv: &raw const level__g_TspSubdiv,
        p_scene: &raw const level__g_pScene,
        p_dyn_light_obj: &raw const level__g_pDynLightObj,
    }
}

fn data_level2p() -> Data {
    use level::*;
    Data {
        draw_ctx: &raw const level2p__g_DrawCtx,
        dyn_light: &raw const level2p__g_DynLight,
        dyn_light_on: &raw const level2p__g_DynLightOn,
        vis_nodes: &raw const level2p__g_VisNodes,
        num_vis_nodes: &raw const level2p__g_NumVisNodes,
        tsp_near_z: &raw const level2p__g_TspNearZ,
        tsp_subdiv: &raw const level2p__g_TspSubdiv,
        p_scene: &raw const level2p__g_pScene,
        p_dyn_light_obj: &raw const level2p__g_pDynLightObj,
    }
}

unsafe fn rd<T: Copy>(p: *const u8, off: usize) -> T {
    (p.add(off) as *const T).read_unaligned()
}

/// Lo que el asm tenía en registros y en el scratchpad mientras dibujaba.
struct Draw {
    verts: *const Vert,
    colors: *mut u32,
    ot: u32,
    prim: *mut u8,
    /// nearZ × 4: se parten los triángulos con algún vértice de SZ menor.
    near4: u32,
    /// `faces_camera` para los que el NCLIP en píxeles enteros descarta por poco.
    exact_cull: bool,
    screen_w: i32,
    screen_h: i32,
    /// Lo que se dibuja más allá de los bordes (extras.rs, el margen de vista).
    margin: (i32, i32),
    light: Option<Light>,
    /// La curva de la niebla del escenario, para la niebla por píxel (fog.rs): (SZ − fogDist) / 2048.
    fog: Option<crate::fog::Curve>,
}

struct Light {
    pos: [i16; 3],
    min: [i16; 3],
    max: [i16; 3],
    rgb: [u8; 3],
    radius_sq: u32,
    /// g_DynLightOn: el fotograma en que nace la explosión, que además quema los colores del escenario.
    burn: bool,
}

/// Hasta dónde (el doble del área en píxeles, del revés) se mira si el NCLIP descarta por el redondeo: el error de
/// redondear cada vértice a medio píxel no da más que esto en los triángulos de la pantalla.
const EXACT_CULL_RANGE: i32 = 512;

/// Si el GTE no ha recortado el SXY a ±1024: si lo ha recortado, el triángulo en píxeles no se parece al de verdad
/// (dibujarlo con él lo estira en franjas a lo ancho de la pantalla) y el NCLIP se queda con lo que dice.
fn unclamped(p: u32) -> bool {
    let ok = |v: i32| v > -1024 && v < 1023;
    ok(s16_lo(p)) && ok(s16_hi(p))
}

/// Lo que deja CompTri_Project del triángulo en curso.
struct Projected {
    sz: [u16; 3],
    sxy: [u32; 3],
    otz: u32,
    /// Bits de los vértices más cerca que nearZ × 4.
    near: u32,
}

fn gte_cmd(op: u32) {
    gte::with(|g| g.command(op));
}
fn gte_mtc2(r: u32, v: u32) {
    gte::with(|g| g.write_data(r, v));
}
fn gte_mfc2(r: u32) -> u32 {
    gte::with(|g| g.read_data(r))
}

/// Carga los tres vértices en V0–V2.
unsafe fn load_verts(verts: *const Vert, idx: [usize; 3]) {
    for (k, &i) in idx.iter().enumerate() {
        let v = *verts.add(i);
        gte_mtc2(k as u32 * 2, (v[0] as u16 as u32) | ((v[1] as u16 as u32) << 16));
        gte_mtc2(k as u32 * 2 + 1, v[2] as i32 as u32);
    }
}

fn s16_lo(v: u32) -> i32 {
    v as u16 as i16 as i32
}
fn s16_hi(v: u32) -> i32 {
    (v >> 16) as u16 as i16 as i32
}

impl Draw {
    /// CompTri_Project: recoge el RTPT del triángulo en curso. None si no se dibuja: de espaldas (NCLIP ≤ 0), muy cerca
    /// y casi sin profundidad (las tres SZ por debajo de 10 y otz < 16), más allá de la tabla (otz / 4 ≥ 0x200) o con los
    /// tres vértices fuera de la pantalla por un mismo lado. El asm miraba aquí el error del GTE leyendo LZCR en vez del
    /// FLAG, así que nunca descartaba por eso; aquí tampoco.
    unsafe fn project(&self, idx: [usize; 3]) -> Option<Projected> {
        gte_cmd(NCLIP);
        let nclip = gte_mfc2(24) as i32;
        let sz = [gte_mfc2(17) as u16, gte_mfc2(18) as u16, gte_mfc2(19) as u16];
        let sxy = [gte_mfc2(12), gte_mfc2(13), gte_mfc2(14)];
        let rescue = || {
            self.exact_cull
                && nclip > -EXACT_CULL_RANGE
                && sxy.iter().all(|&p| unclamped(p))
                && self.faces_camera(idx)
        };
        if nclip <= 0 && !rescue() {
            return None;
        }
        let max = *sz.iter().max().unwrap() as u32;
        let min = *sz.iter().min().unwrap() as u32;
        let otz = (3 * max + min) >> 4;
        let mut near = 0;
        if self.near4 != 0 {
            for (i, &z) in sz.iter().enumerate() {
                if (z as u32) < self.near4 {
                    near |= 1 << i;
                }
            }
        }
        if max < 10 && otz < 0x10 {
            return None;
        }
        // Con más distancia de dibujo (extras.rs) se queda, en la última entrada (`link`).
        if otz >> 2 >= 0x200 && !crate::extras::far_draw() {
            return None;
        }
        // Fuera de la pantalla: 1 y 2, a la izquierda o a la derecha; 4 y 8, por arriba o por abajo.
        let out = |p: u32| {
            let (x, y) = (s16_lo(p), s16_hi(p));
            let (mx, my) = self.margin;
            let cx = if x < -mx { 1 } else if x < self.screen_w + mx { 0 } else { 2 };
            let cy = if y < -my { 4 } else if y < self.screen_h + my { 0 } else { 8 };
            cx | cy
        };
        let codes = sxy.map(out);
        if codes.iter().all(|&c| c != 0) && codes[0] & codes[1] & codes[2] != 0 {
            return None;
        }
        Some(Projected { sz, sxy, otz, near })
    }

    /// Si el triángulo mira a la cámara con sus vértices donde de verdad caen (sin redondear a píxeles). El NCLIP de
    /// la consola mira las posiciones en píxeles enteros: los triángulos muy finos (un suelo visto casi de canto, lo
    /// lejano) le salen sin área o del revés y no se dibujan; en la consola el hueco no llegaba a un píxel, pero con
    /// más resolución y subpíxel quedaba una raya negra o del cielo entre sus vecinos. La cuenta es en enteros hasta
    /// el espacio de la cámara (`Gte::camera`), así que da lo mismo en todas partes (cambia la memoria del juego: va
    /// con el recorte cercano, que está en las grabaciones, y no en las de antes, `replay::exact_cull`).
    unsafe fn faces_camera(&self, idx: [usize; 3]) -> bool {
        let c = idx.map(|i| {
            let v = *self.verts.add(i);
            gte::with(|g| g.camera([v[0], v[1], v[2]])).0
        });
        if c.iter().any(|v| v[2] < 1.0) {
            return false;
        }
        let h = gte::with(|g| g.read_ctrl(26) & 0xFFFF) as f64;
        let p = c.map(|v| (v[0] * h / v[2], v[1] * h / v[2]));
        let cross = (p[1].0 - p[0].0) * (p[2].1 - p[0].1) - (p[1].1 - p[0].1) * (p[2].0 - p[0].0);
        cross > 0.05
    }

    /// Enlaza la primitiva `prim` en la entrada `otz / 4` de la tabla (la 0x1FD, si queda más allá: extras.rs).
    unsafe fn link(&self, prim: *mut u8, otz: u32) {
        // Más allá de la tabla (extras.rs), en la 0x1FD: la última con búfer de profundidad, después del cielo.
        let e = if otz >> 2 >= 0x200 { 0x1FD } else { otz >> 2 };
        let entry = (self.ot + e * 4) as usize as *mut u32;
        *(prim as *mut u32) = *entry | 0x0900_0000;
        *entry = prim as u32 & 0x00FF_FFFF;
    }

    /// Tri_Emit: el SubTri como POLY_GT3, en la entrada (3 × la mayor + la menor de las tres SZ dadas) / 64. No lo
    /// dibuja si esa cuenta, antes de dividir entre 4, no pasa de 0.
    unsafe fn emit(&mut self, t: &SubTri, z: [u16; 3]) {
        let max = *z.iter().max().unwrap() as i32;
        let min = *z.iter().min().unwrap() as i32;
        let otz = (3 * max + min) >> 4;
        if otz <= 0 {
            return;
        }
        let p = self.prim as *mut u32;
        for k in 0..3 {
            *p.add(1 + k * 3) = t.rgb[k];
            *p.add(2 + k * 3) = t.sxy[k];
        }
        *p.add(3) = t.tex[0];
        *p.add(6) = t.tex[1];
        *p.add(9) = t.tex[2] & 0xFFFF;
        if let Some(ex) = t.ex {
            crate::gfx::note_exact(self.prim as usize + 4, t.sxy, ex);
        }
        self.link(self.prim, otz as u32);
        self.prim = self.prim.add(PRIM_SIZE);
    }

    /// RTPS de un punto: su SZ y su posición en pantalla.
    fn rtps(p: [i16; 3]) -> (u16, u32) {
        gte_mtc2(0, (p[0] as u16 as u32) | ((p[1] as u16 as u32) << 16));
        gte_mtc2(1, p[2] as i32 as u32);
        gte_cmd(RTPS);
        (gte_mfc2(19) as u16, gte_mfc2(14))
    }

    /// Tri_Subdivide y Tri_SubdivideMulti: parte un triángulo con vértices demasiado cerca (bits 0–2 de `bits`) por los
    /// puntos medios de sus aristas y manda los trozos (o los vuelve a partir, hasta `depth` niveles más).
    unsafe fn subdivide(&mut self, t: &SubTri, bits: u32, depth: i32) {
        match bits & 7 {
            1 => self.subdivide_one(t, bits, depth, [0, 1, 2]),
            2 => self.subdivide_one(t, bits, depth, [1, 2, 0]),
            4 => self.subdivide_one(t, bits, depth, [2, 0, 1]),
            3 => self.subdivide_multi(t, bits, depth, [2, 0, 1]),
            5 => self.subdivide_multi(t, bits, depth, [1, 2, 0]),
            6 | 7 => self.subdivide_multi(t, bits, depth, [0, 1, 2]),
            _ => {}
        }
    }

    /// El punto medio de dos vértices del triángulo, proyectado, con su uv y su color.
    fn mid(t: &SubTri, a: usize, b: usize) -> SubVert {
        let pos: [i16; 3] = std::array::from_fn(|k| ((t.pos[a][k] as i32 + t.pos[b][k] as i32) >> 1) as i16);
        let (sz, sxy) = Self::rtps(pos);
        let ex = crate::gfx::last_one().filter(|v| v.w > 0.0);
        let (ua, ub) = (t.tex[a] & 0xFFFF, t.tex[b] & 0xFFFF);
        let uv = (((ua & 0xFF) + (ub & 0xFF)) >> 1) | ((((ua >> 8) + (ub >> 8)) >> 1) << 8);
        let rgb = (0..3).fold(0, |acc, k| {
            let s = k * 8;
            acc | ((((t.rgb[a] >> s) & 0xFF) + ((t.rgb[b] >> s) & 0xFF)) >> 1) << s
        });
        (pos, sz, sxy, uv, rgb, ex)
    }

    /// Un triángulo hecho de tres puntos (posición, SZ, pantalla, uv, color), con la CLUT, la página y el código del de
    /// partida.
    fn child(t: &SubTri, p: [SubVert; 3]) -> SubTri {
        let mut c = SubTri::default();
        for k in 0..3 {
            c.pos[k] = p[k].0;
            c.sz[k] = p[k].1;
            c.sxy[k] = p[k].2;
            c.tex[k] = p[k].3 & 0xFFFF;
            c.rgb[k] = p[k].4;
        }
        c.tex[0] |= t.tex[0] & 0xFFFF_0000;
        c.tex[1] |= t.tex[1] & 0xFFFF_0000;
        c.rgb[0] = (c.rgb[0] & 0x00FF_FFFF) | (t.rgb[0] & 0xFF00_0000);
        c.ex = (|| Some([p[0].5?, p[1].5?, p[2].5?]))();
        c
    }

    fn corner(t: &SubTri, i: usize) -> SubVert {
        (t.pos[i], t.sz[i], t.sxy[i], t.tex[i], t.rgb[i], t.ex.map(|e| e[i]))
    }

    /// Un solo vértice cerca, A (y luego B y C en orden): A-mAB-mAC, mAB-B-mAC y B-C-mAC. Cada uno se vuelve a partir
    /// solo si alguno de sus puntos medios queda cerca. Como en el asm, la profundidad del primero sale de mAB, mAC y mAC
    /// (la de A no cuenta) y A cuenta como cerca en el primero solo si es el vértice 0 del de partida.
    unsafe fn subdivide_one(&mut self, t: &SubTri, bits: u32, depth: i32, [a, b, c]: [usize; 3]) {
        let mab = Self::mid(t, a, b);
        let mac = Self::mid(t, a, c);
        let (pa, pb, pc) = (Self::corner(t, a), Self::corner(t, b), Self::corner(t, c));
        let n_ab = ((mab.1 as u32) < self.near4) as u32;
        let n_ac = ((mac.1 as u32) < self.near4) as u32;
        let s0 = Self::child(t, [pa, mab, mac]);
        let s1 = Self::child(t, [mab, pb, mac]);
        let s2 = Self::child(t, [pb, pc, mac]);
        let b0 = (n_ab << 1) | (n_ac << 2) | (bits & 1);
        if b0 & 6 != 0 && depth != 0 {
            self.subdivide(&s0, b0, depth - 1);
        } else {
            self.emit(&s0, [mab.1, mac.1, mac.1]);
        }
        let b1 = n_ab | (n_ac << 2);
        if b1 & 5 != 0 && depth != 0 {
            self.subdivide(&s1, b1, depth - 1);
        } else {
            self.emit(&s1, s1.sz);
        }
        let b2 = n_ac << 2;
        if b2 & 4 != 0 && depth != 0 {
            self.subdivide(&s2, b2, depth - 1);
        } else {
            self.emit(&s2, s2.sz);
        }
    }

    /// Dos o tres vértices cerca: cuatro triángulos por los puntos medios de las tres aristas, empezando por el del
    /// centro (mAC-mAB-mBC), que se parte si alguno de sus vértices queda cerca; los de las esquinas, si alguno de sus
    /// dos puntos medios (en el de B y el de C, también si su esquina estaba cerca en el de partida y cae, por su índice
    /// allí, en un bit que se mira).
    unsafe fn subdivide_multi(&mut self, t: &SubTri, bits: u32, depth: i32, [a, b, c]: [usize; 3]) {
        let mac = Self::mid(t, a, c);
        let mbc = Self::mid(t, b, c);
        let mab = Self::mid(t, a, b);
        let (pa, pb, pc) = (Self::corner(t, a), Self::corner(t, b), Self::corner(t, c));
        let near = |m: &SubVert| ((m.1 as u32) < self.near4) as u32;
        let (n_ac, n_ab, n_bc) = (near(&mac), near(&mab), near(&mbc));
        let s0 = Self::child(t, [pa, mab, mac]);
        let s1 = Self::child(t, [mab, pb, mbc]);
        let s2 = Self::child(t, [mac, mbc, pc]);
        let s3 = Self::child(t, [mac, mab, mbc]);
        // El bit de una esquina del de partida, en el sitio de su índice allí.
        let orig = |i: usize| (1u32 << i) & bits;

        let b3 = n_ac | (n_ab << 1) | (n_bc << 2);
        if b3 & 7 != 0 && depth - 1 >= 0 {
            self.subdivide(&s3, b3, depth - 1);
        } else {
            self.emit(&s3, [mac.1, mbc.1, mab.1]);
        }
        let b0 = (n_ab << 1) | (n_ac << 2);
        if b0 & 6 != 0 && depth != 0 {
            self.subdivide(&s0, b0 | orig(a), depth - 1);
        } else {
            self.emit(&s0, s0.sz);
        }
        let b1 = n_ab | (n_bc << 2) | orig(b);
        if b1 & 5 != 0 && depth - 1 >= 0 {
            self.subdivide(&s1, b1, depth - 1);
        } else {
            self.emit(&s1, s1.sz);
        }
        let b2 = n_ac | (n_bc << 1) | orig(c);
        if b2 & 3 != 0 && depth - 1 >= 0 {
            self.subdivide(&s2, b2, depth - 1);
        } else {
            self.emit(&s2, s2.sz);
        }
    }

    /// Recorte de verdad contra el plano cercano (`clip_near`), en la tabla como los triángulos partidos.
    unsafe fn near_clip(&mut self, idx: [usize; 3], tex: [u32; 3], rgb: [u32; 3]) {
        let pos = idx.map(|i| {
            let v = *self.verts.add(i);
            [v[0], v[1], v[2]]
        });
        let (n, tris) = clip_near(pos, idx, tex, rgb);
        for t in &tris[..n] {
            // En la entrada de su vértice más cercano (nunca en la 0 ni la 1: el arma, la mira, el marcador), no en la de
            // la media como la consola: aquí no se parte, y un triángulo largo del suelo iría entero muy atrás; con la
            // holgura del búfer de profundidad por entrada, lo de detrás (la base de un muro) le ganaba de cerca.
            let m = t.sz.iter().copied().min().unwrap_or(0).max(32);
            self.emit(t, [m; 3]);
            // Sin niebla, como los partidos de la consola; por píxel, con la suya.
            if let Some(f) = self.fog {
                for k in 0..3 {
                    crate::fog::note(t.sxy[k], t.rgb[k], t.rgb[k], f);
                }
            }
        }
    }

    /// CompTri_Shade: la luz dinámica en los tres vértices. Con `burn` (el fotograma en que nace la explosión), antes
    /// oscurece para siempre los colores del escenario de los vértices dentro del alcance: la quemadura.
    unsafe fn shade(&self, light: &Light, idx: [usize; 3], colors: &mut [u32; 3], burn: bool) {
        let d2: [u32; 3] = idx.map(|i| {
            let v = *self.verts.add(i);
            let d: [i32; 3] = std::array::from_fn(|k| v[k] as i32 - light.pos[k] as i32);
            // SQR0: IR1..3 (16 bits) al cuadrado, en MAC1..3; la suma, en 32 bits sin signo como el asm.
            for k in 0..3 {
                gte_mtc2(9 + k as u32, d[k] as u32);
            }
            gte_cmd(SQR0);
            (0..3).fold(0u32, |s, k| s.wrapping_add(gte_mfc2(25 + k)))
        });
        // (d² << 8) / (radiusSq >> 8), con la división de MIPS (por cero, ±1).
        let ratio = |d: u32| -> i32 {
            let n = (d << 8) as i32;
            let q = (light.radius_sq >> 8) as i32;
            if q == 0 {
                if n >= 0 { -1 } else { 1 }
            } else {
                n.wrapping_div(q)
            }
        };
        if burn {
            for k in 0..3 {
                if light.radius_sq < d2[k] {
                    continue;
                }
                let f = (0x10000i32.wrapping_sub(ratio(d2[k]))) >> 3;
                let c = self.colors.add(idx[k]) as *mut u8;
                for ch in 0..3 {
                    let v = *c.add(ch) as i32;
                    let n = v - (v.wrapping_mul(f) >> 16);
                    *c.add(ch) = if n < 1 { 1 } else { n as u8 };
                }
            }
        }
        for k in 0..3 {
            if light.radius_sq < d2[k] {
                continue;
            }
            let f = 0x10000u32.wrapping_sub(ratio(d2[k]) as u32);
            let mut out = 0;
            for ch in 0..3 {
                let add = f.wrapping_mul(light.rgb[ch] as u32) >> 16;
                let v = ((colors[k] >> (ch * 8)) & 0xFF).wrapping_add(add);
                out |= v.min(0xFF) << (ch * 8);
            }
            colors[k] = out;
        }
    }
}

/// Comp_BoxOverlap: ¿toca la caja del nodo la de la luz?
unsafe fn box_overlap(light: &Light, node: *const u8) -> bool {
    let nmin: [i16; 3] = rd(node, 0);
    let nmax: [i16; 3] = rd(node, 6);
    (0..3).all(|k| light.min[k] < nmax[k]) && (0..3).all(|k| nmin[k] < light.max[k])
}

/// Compartment_DrawPolys: manda los triángulos de los nodos de g_VisNodes. `prims`, el búfer de primitivas (devuelve
/// por dónde ha llegado); `lim`, su límite; `mdl`, el RenderObj del compartimento; `ot`, la tabla de ordenación.
unsafe fn draw_polys(d: &Data, prims: *mut u8, lim: *mut u8, mdl: *const u8, ot: u32) -> *mut u8 {
    let scene = *d.p_scene;
    let light_obj = *d.p_dyn_light_obj;
    let light = (!light_obj.is_null()).then(|| {
        let radius: i16 = rd(d.dyn_light, 4);
        let pos: [i16; 3] = std::array::from_fn(|k| (rd::<i32>(light_obj, OBJ_POS + k * 4) >> 16) as i16);
        Light {
            pos,
            min: pos.map(|p| p.wrapping_sub(radius)),
            max: pos.map(|p| p.wrapping_add(radius)),
            rgb: rd(d.dyn_light, 0),
            radius_sq: rd(d.dyn_light, 8),
            burn: *d.dyn_light_on != 0,
        }
    });
    let def: *const u8 = rd(mdl, RO_DEF);
    let mut st = Draw {
        verts: rd(mdl, RO_VERTS),
        colors: rd(def, DEF_TSP_COLORS),
        ot,
        prim: prims,
        near4: *d.tsp_near_z << 2,
        exact_cull: crate::extras::near_clip() && crate::replay::exact_cull(),
        screen_w: rd::<i32>(d.draw_ctx, CTX_VIEW_W) as u16 as i32,
        screen_h: rd::<i32>(d.draw_ctx, CTX_VIEW_H) as u16 as i32,
        margin: crate::extras::view_margin().unwrap_or((0, 0)),
        light,
        fog: None,
    };
    let anim_colors: u32 = rd(scene, SCENE_ANIM_COLORS);
    let fog_dist = rd::<u16>(scene, SCENE_FOG_DIST) as u32;
    if crate::fog::on() {
        let fc = (0..3).fold(0, |acc, i| acc | (((gte::with(|g| g.read_ctrl(21 + i)) as i32 >> 4).clamp(0, 255) as u32) << (i * 8)));
        st.fog = Some(crate::fog::Curve { a: -(fog_dist as f32) / 2048.0, b: 0.0, c: 1.0 / 2048.0, color: fc });
    }
    let room = |p: *mut u8| (p as usize + PRIM_MARGIN) < lim as usize;
    let near_on = crate::extras::near_clip();
    let h = gte::with(|g| g.read_ctrl(26)) & 0xFFFF;

    let mut n = *d.num_vis_nodes;
    loop {
        n -= 1;
        if n < 0 || !room(st.prim) {
            break;
        }
        let node = *d.vis_nodes.add(n as usize);
        let lit = st.light.as_ref().is_some_and(|l| box_overlap(l, node));
        let polys: *const CompPoly = rd(node, NODE_FACES);
        let count: i32 = rd(node, NODE_NUM_FACES);
        if count == 0 {
            continue;
        }
        load_verts(st.verts, (*polys).verts());
        gte_cmd(RTPT);
        for i in 0..count as usize {
            if !room(st.prim) {
                return st.prim;
            }
            let poly = *polys.add(i);
            // El siguiente triángulo se carga en el GTE mientras se mira este (el último se carga a sí mismo).
            let next = *polys.add(if i + 1 < count as usize { i + 1 } else { i });
            let idx = poly.verts();
            // Con un vértice detrás de la cámara o tan cerca que el GTE no sabe dividir, la consola lo descartaba o lo
            // deformaba (el muro se abre al pegarse a él): se recorta de verdad (`near_clip`). Con el recorte, tampoco
            // se parten los cercanos (era para que la textura no se torciera en la consola): un triángulo partido junto
            // a uno entero deja grietas en la arista que comparten.
            let too_near = (17..20).any(|r| gte_mfc2(r) * 2 <= h);
            let pr = st.project(idx);
            // Dónde caen de verdad sus tres vértices (las tres proyecciones de su RTPT), para el renderizador por GPU:
            // buscarlos por su SXY falla cuando otro vértice, a menudo lejano, cae en el mismo píxel.
            let ex3 = pr.as_ref().and_then(|p| exact_corners(p.sxy));
            let near = pr.as_ref().is_some_and(|p| p.near != 0);
            let cams = (near_on && (near || too_near)).then(|| {
                idx.map(|i| {
                    let v = *st.verts.add(i);
                    gte::with(|g| g.camera([v[0], v[1], v[2]])).0
                })
            });
            let clip = cams.filter(|c| near || c.iter().any(|v| v[2] * 2.0 <= h as f64));
            if pr.is_none() && clip.is_none() {
                load_verts(st.verts, next.verts());
                gte_cmd(RTPT);
                continue;
            }
            load_verts(st.verts, next.verts());
            let mut col = idx.map(|i| *st.colors.add(i));
            // Colores animados: con azul 0 y rojo < 0x28 (el verde no se mira), el de animColorTab[rojo].
            if anim_colors != 0 {
                for c in col.iter_mut() {
                    if *c & 0x00FF_00FF < 0x28 {
                        let tab: u32 = rd(scene, SCENE_ANIM_COLORS + 4 + (*c & 0xFF) as usize * 20 + 12);
                        *c = (*c & 0xFF00_0000) | (tab & 0x00FF_FFFF);
                    }
                }
            }
            if lit {
                // La quemadura, solo en los triángulos que dibujaba la consola (no en los que añade `near_clip`).
                let l = st.light.as_ref().unwrap();
                st.shade(l, idx, &mut col, l.burn && pr.is_some());
            }
            let code: u8 = if poly.tpage_uv2 & 0x4000 != 0 { 0x36 } else { 0x34 };
            if clip.is_some() {
                let tex = [
                    poly.uv0 as u32 | ((poly.clut_uv1 & 0xFFFF) << 16),
                    (poly.clut_uv1 >> 16) | ((poly.tpage_uv2 & 0xFFF) << 16),
                    poly.tpage_uv2 >> 16,
                ];
                col[0] = (col[0] & 0x00FF_FFFF) | ((code as u32) << 24);
                st.near_clip(idx, tex, col);
                // El recorte ha usado el GTE: se vuelve a cargar el siguiente.
                load_verts(st.verts, next.verts());
                gte_cmd(RTPT);
                continue;
            }
            let pr = pr.unwrap();
            if pr.near == 0 {
                // Entero, con niebla hacia el color lejano (DPCS) si otz × 4 pasa de Scene.fogDist.
                let raw = col;
                if fog_dist < pr.otz << 2 {
                    for k in 0..3 {
                        let ir0 = ((pr.sz[k] as i32 - fog_dist as i32) << 1).clamp(0, 0x1000);
                        gte_mtc2(6, col[k]);
                        gte_mtc2(8, ir0 as u32);
                        gte_cmd(DPCS);
                        col[k] = gte_mfc2(22);
                    }
                }
                let p = st.prim as *mut u32;
                for k in 0..3 {
                    *p.add(1 + k * 3) = col[k];
                    *p.add(2 + k * 3) = pr.sxy[k];
                    if let Some(f) = st.fog {
                        crate::fog::note_at(p.add(2 + k * 3) as usize, pr.sxy[k], col[k], raw[k], f);
                    }
                }
                *p.add(3) = poly.uv0 as u32 | ((poly.clut_uv1 & 0xFFFF) << 16);
                *p.add(6) = (poly.clut_uv1 >> 16) | ((poly.tpage_uv2 & 0xFFF) << 16);
                *(p.add(9) as *mut u16) = (poly.tpage_uv2 >> 16) as u16;
                *(st.prim.add(7)) = code;
                if let Some(e) = ex3 {
                    crate::gfx::note_exact(st.prim as usize + 4, pr.sxy, e);
                }
                st.link(st.prim, pr.otz);
                st.prim = st.prim.add(PRIM_SIZE);
                gte_cmd(RTPT);
            } else {
                // Con vértices muy cerca: se parte (sin niebla).
                let mut t = SubTri { sz: pr.sz, sxy: pr.sxy, rgb: col, ex: ex3, ..Default::default() };
                for k in 0..3 {
                    let v = *st.verts.add(idx[k]);
                    t.pos[k] = [v[0], v[1], v[2]];
                }
                t.tex[0] = poly.uv0 as u32 | ((poly.clut_uv1 & 0xFFFF) << 16);
                t.tex[1] = (poly.clut_uv1 >> 16) | ((poly.tpage_uv2 & 0xFFF) << 16);
                t.tex[2] = poly.tpage_uv2 >> 16;
                t.rgb[0] = (t.rgb[0] & 0x00FF_FFFF) | ((code as u32) << 24);
                st.subdivide(&t, pr.near, *d.tsp_subdiv - 1);
                // La partición ha usado el GTE: se vuelve a cargar el siguiente.
                load_verts(st.verts, next.verts());
                gte_cmd(RTPT);
            }
        }
    }
    st.prim
}

/// Las tres últimas proyecciones del GTE, si son las de este triángulo: cada una cae en el píxel de su SXY (o, si el
/// GTE la recortó, fuera de la pantalla como su SXY). Si no, nada (se buscan por el SXY como siempre).
fn exact_corners(sxy: [u32; 3]) -> Option<[crate::gfx::VPos; 3]> {
    if !crate::gfx::active() {
        return None;
    }
    let e = crate::gfx::last3_exact()?;
    let ok = (0..3).all(|k| {
        let (sx, sy) = (s16_lo(sxy[k]) as f32, s16_hi(sxy[k]) as f32);
        let clipped = |v: f32| v <= -1024.0 || v >= 1023.0;
        let fits = |p: f32, s: f32| clipped(s) || (p - s).abs() < 1.0;
        e[k].w > 0.0 && fits(e[k].x, sx) && fits(e[k].y, sy)
    });
    ok.then_some(e)
}

#[no_mangle]
pub unsafe extern "C" fn Compartment_DrawPolys(prims: *mut u8, lim: *mut u8, mdl: *const u8, ot: u32) -> *mut u8 {
    draw_polys(&data_level(), prims, lim, mdl, ot)
}

#[no_mangle]
pub unsafe extern "C" fn Compartment_DrawPolys2P(prims: *mut u8, lim: *mut u8, mdl: *const u8, ot: u32) -> *mut u8 {
    draw_polys(&data_level2p(), prims, lim, mdl, ot)
}

extern "C" {
    fn level2p__Compartment_CullTree(root: *const u8);
}

/// Compartment_CullTreeAsm (game_80010000.c): la versión en asm de Compartment_CullTree de LEVEL2P, la que corre
/// siempre (g_TspCullAsm vale 1). Recorre el árbol igual que el C (las cajas contra los planos de la vista de
/// g_pDrawCamera, sin máscaras de visibilidad) y apunta las hojas en g_VisNodes, así que aquí es el C.
#[no_mangle]
pub unsafe extern "C" fn Compartment_CullTreeAsm(root: *const u8) {
    level2p__Compartment_CullTree(root)
}

/// Lo que queda de un triángulo (`pos`, en el espacio del modelo, con la rotación y la traslación del GTE cargadas) por
/// delante de un plano cercano en el espacio de la cámara: uno o dos triángulos, o ninguno si está de espaldas (mirado
/// en 3D: con un vértice detrás de la cámara, el NCLIP de la consola no vale) o todo detrás. Para lo que la consola
/// descartaba o deformaba al tenerlo encima (extras.rs). Los vértices nuevos, en el borde, se interpolan en el espacio
/// del modelo y se proyectan con el GTE (RTPS: cambia V0 y lo proyectado); son los mismos para los dos triángulos que
/// comparten la arista si `keys` (los índices de los vértices) lo son, porque se calculan desde el de clave menor. `tex`
/// y `rgb`, como en SubTri (las uv en los 16 bits bajos; la CLUT, la página y el código, arriba en los dos primeros).
unsafe fn clip_near(pos: [[i16; 3]; 3], keys: [usize; 3], tex: [u32; 3], rgb: [u32; 3]) -> (usize, [SubTri; 2]) {
    const Z_CLIP: f64 = 16.0;
    let mut out = [SubTri::default(); 2];
    let cam = pos.map(|p| gte::with(|g| g.camera(p)).0);
    let [a, b, c] = cam;
    // El signo de NCLIP cuando las tres z son positivas.
    let det =
        a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
    if det <= 0.0 {
        return (0, out);
    }
    let lerp8 = |x: u32, y: u32, n: usize, t: f64| {
        (0..n).fold(0u32, |acc, k| {
            let (p, q) = (((x >> (k * 8)) & 0xFF) as f64, ((y >> (k * 8)) & 0xFF) as f64);
            acc | (((p + (q - p) * t).round() as u32).min(0xFF) << (k * 8))
        })
    };
    let inside = |k: usize| cam[k][2] >= Z_CLIP;
    let mut poly = [([0i16; 3], 0u32, 0u32); 4];
    let mut n = 0;
    for k in 0..3 {
        let j = (k + 1) % 3;
        if inside(k) {
            poly[n] = (pos[k], tex[k] & 0xFFFF, rgb[k] & 0x00FF_FFFF);
            n += 1;
        }
        if inside(k) != inside(j) {
            let (p, q) = if keys[k] < keys[j] { (k, j) } else { (j, k) };
            let t = (Z_CLIP - cam[p][2]) / (cam[q][2] - cam[p][2]);
            let pp =
                std::array::from_fn(|m| (pos[p][m] as f64 + (pos[q][m] as f64 - pos[p][m] as f64) * t).round() as i16);
            poly[n] = (pp, lerp8(tex[p], tex[q], 2, t), lerp8(rgb[p], rgb[q], 3, t));
            n += 1;
        }
    }
    if n < 3 {
        return (0, out);
    }
    let mut ex = [crate::gfx::VPos::default(); 4];
    let proj: [(u16, u32); 4] = std::array::from_fn(|k| {
        if k < n {
            let r = Draw::rtps(poly[k].0);
            ex[k] = crate::gfx::last_exact();
            r
        } else {
            (0, 0)
        }
    });
    for (o, tri) in out.iter_mut().zip([[0, 1, 2], [0, 2, 3]]).take(n - 2) {
        for (m, &k) in tri.iter().enumerate() {
            o.pos[m] = poly[k].0;
            o.sz[m] = proj[k].0;
            o.sxy[m] = proj[k].1;
            o.tex[m] = poly[k].1;
            o.rgb[m] = poly[k].2;
        }
        o.ex = Some(tri.map(|k| ex[k]));
        o.tex[0] |= tex[0] & 0xFFFF_0000;
        o.tex[1] |= tex[1] & 0xFFFF_0000;
        o.rgb[0] |= rgb[0] & 0xFF00_0000;
    }
    (n - 2, out)
}

/// Para render.c (RenderObj_DrawTris, con PORT): un triángulo de un modelo rígido que la consola descartaba por el GTE
/// (un vértice detrás de la cámara o demasiado cerca), recortado (`clip_near`) y enlazado en `ot` como POLY_GT3 con
/// `cols` (el código en el byte alto del primero). Devuelve por dónde siguen las primitivas; no pasa de `end`. No cuenta
/// como dibujado para el juego (eso decide qué objetos se ven).
#[no_mangle]
pub unsafe extern "C" fn port_near_model_tri(
    prim: *mut u8,
    end: *mut u8,
    verts: *const Vert,
    tri: *const u32,
    cols: *const u32,
    ot: *mut u32,
) -> *mut u8 {
    let idx = *tri.add(3);
    let keys = [(idx & 0x3FF) as usize, ((idx >> 10) & 0x3FF) as usize, ((idx >> 20) & 0x3FF) as usize];
    let pos = keys.map(|i| {
        let v = *verts.add(i);
        [v[0], v[1], v[2]]
    });
    let tex = [*tri, *tri.add(1), *tri.add(2) & 0xFFFF];
    let rgb = [*cols, *cols.add(1), *cols.add(2)];
    let (n, tris) = clip_near(pos, keys, tex, rgb);
    let mut p = prim;
    for t in &tris[..n] {
        if p.add(PRIM_SIZE) > end {
            break;
        }
        let w = p as *mut u32;
        for k in 0..3 {
            *w.add(1 + k * 3) = t.rgb[k];
            *w.add(2 + k * 3) = t.sxy[k];
        }
        *w.add(3) = t.tex[0];
        *w.add(6) = t.tex[1];
        *w.add(9) = t.tex[2] & 0xFFFF;
        if let Some(ex) = t.ex {
            crate::gfx::note_exact(p as usize + 4, t.sxy, ex);
        }
        *w = *ot | 0x0900_0000;
        *ot = p as u32 & 0x00FF_FFFF;
        p = p.add(PRIM_SIZE);
    }
    p
}

/// Para render.c: recortar lo que la consola descartaba (extras.rs).
#[no_mangle]
pub extern "C" fn port_near_clip() -> i32 {
    crate::extras::near_clip() as i32
}
