//! Fotogramas intermedios (fase 8): el juego va a 30 fotogramas por segundo y la ventana a 60. Entre dos fotogramas
//! del juego, el motor vuelve a pintar el último con la cámara y los modelos a medio camino del siguiente.
//!
//! Solo mira, como el renderizador por GPU (gfx.rs): nada de lo que hace vuelve al juego.
//!
//! - **Qué es cada vértice.** El C avisa de qué está dibujando (src/level/port_draw.h: el escenario, un objeto, el
//!   arma, el cielo) y con qué cámara (`port_draw_camera`). El GTE apunta cada vértice que proyecta con su posición
//!   en el espacio de la cámara, de qué es y su número de orden dentro de ello (`note_vertex`), junto a su posición en
//!   pantalla (`gfx::note_sxy`).
//! - **Qué se pintó.** Mientras la GPU recorre la tabla de ordenación de un nivel (`DrawOTag`), se guarda cada
//!   primitiva que se manda a la tarjeta, con lo 3D de sus vértices (`rec_*`). Dos fotogramas: uno por búfer.
//! - **El intermedio.** Mientras la ventana enseña el fotograma A y el siguiente (B) ya está pintado en el otro búfer,
//!   en el retrazado de en medio se pinta B en el sitio de A (`before_present`), con:
//!   - la cámara a medio camino entre la de A y la de B (posición en línea recta, giro por el arco);
//!   - el escenario, quieto en el mundo: solo cambia la cámara;
//!   - cada objeto, vértice a vértice entre su posición en A y en B (emparejados por su orden dentro del objeto; si
//!     el objeto no tiene los mismos vértices en los dos, se queda en B);
//!   - el arma, igual pero en el espacio de la cámara (va con ella);
//!   - estrellas y luna (entera, desde su centro), solo con el giro de la cámara (las estrellas son puntos 2D: su
//!     posición 3D sale de la de su proyección, `rec_rect`);
//!   - los sprites montados alrededor de un punto proyectado (humo, polvo de los impactos), enteros con ese punto, sin
//!     deformarse (una esquina que caía por casualidad en el píxel de un vértice del escenario se iba con él y el
//!     sprite se estiraba al mover la cámara);
//!   - el resto de lo 2D del mundo (chispas), movido con la cámara a la profundidad de su entrada en la tabla;
//!   - el marcador, la mira y el cielo de fondo, igual.
//!
//!   Antes de B se pinta el escenario de A: lo que se ve a medio giro y B no dibujó (el juego recorta lo que queda
//!   fuera de su vista) lo tapa A, que lo tenía.
//!
//! `MOH_INTERP=0` lo quita. `MOH_INTERP_T=x` fija la posición del intermedio (0-1; 1 es B tal cual, para comparar).

use crate::gfx::{Mode, Vert};
use std::collections::HashMap;
use std::ptr::addr_of_mut;

pub const NONE: u8 = 0;
/// La entrada de la tabla con la que va el relleno de huecos (`gap_fill`): su holgura en el búfer de profundidad
/// (`MOH_DEPTH_SLACK` por entrada) lo deja detrás de cualquier profundidad del escenario.
const GAP_ENTRY: u32 = 0x2000;
pub const WORLD: u8 = 1;
pub const VIEW: u8 = 2;
pub const OBJ: u8 = 3;
pub const SKY: u8 = 4;

/// Lo 3D de un vértice proyectado por el GTE.
#[derive(Clone, Copy, Default)]
pub struct V3 {
    /// Fotograma en el que se proyectó (`State::building`); 0, nada.
    pub frame: u32,
    pub kind: u8,
    /// Índice en `Frame::tags` del fotograma.
    pub tag: u16,
    /// Orden dentro de su etiqueta.
    pub ord: u32,
    /// Un vértice nuevo del recorte cercano (gpu.rs), entre `ord` y `ord2` de su etiqueta a `k` del primero: en A
    /// se busca en el mismo punto entre los dos (sin esto tomaba la posición de `ord` y el arma fija se encogía).
    pub ord2: u32,
    pub k: f32,
    /// Posición en el espacio de la cámara (unidades del mundo).
    pub c: [f32; 3],
    /// Distancia de proyección (H) y centro (OFX, OFY) con que se proyectó.
    pub h: f32,
    pub of: [f32; 2],
}

/// La cámara de un fotograma: p_cámara = r·p_mundo + t.
#[derive(Clone, Copy, Default)]
struct Cam {
    r: [[f32; 3]; 3],
    t: [f32; 3],
    h: f32,
}

#[derive(Clone, Copy)]
struct Tag {
    kind: u8,
    id: usize,
    start: u32,
    count: u32,
}

#[derive(Clone, Copy)]
enum Op {
    /// Triángulos: `start..start+n` de `Frame::verts` y `Frame::v3`. `persp`: con profundidad (si no, w = 1).
    /// `anchor`: un sprite montado alrededor de un punto proyectado: lo 3D de ese punto y dónde cayó en pantalla.
    Tris { m: Mode, start: u32, n: u32, entry: Option<u32>, persp: bool, anchor: Option<(V3, f32, f32)> },
    /// `at`: un punto del cielo (una estrella), con lo 3D de su esquina y dónde cae de verdad en pantalla.
    Rect { m: Mode, x: i32, y: i32, w: i32, h: i32, color: u32, uv: (i32, i32), entry: Option<u32>, at: Option<(V3, f32, f32)> },
    Line { m: Mode, a: Vert, b: Vert, entry: Option<u32> },
    Fill { x: i32, y: i32, w: i32, h: i32, color: u32 },
}

#[derive(Default)]
struct Frame {
    id: u32,
    vsync: u32,
    cam: Cam,
    /// Desplazamiento de dibujo y área de dibujo de la GPU al empezar.
    off: (i32, i32),
    area: (i32, i32, i32, i32),
    /// El relleno de fondo del área (el de `PutDrawEnv`), si lo hubo.
    bg: Option<(i32, i32, i32, i32, u32)>,
    tags: Vec<Tag>,
    /// Posiciones en el espacio de la cámara de todo lo que proyectó el GTE, por etiqueta.
    pos: Vec<[f32; 3]>,
    ops: Vec<Op>,
    verts: Vec<Vert>,
    v3: Vec<V3>,
    /// Profundidad media por entrada de la tabla (para lo 2D).
    zk: f32,
    /// Centro de proyección del escenario.
    of: [f32; 2],
    /// Se puede usar (no hubo nada que no se sepa repetir).
    ok: bool,
    /// Lo que el juego había gastado del ratón cuando se puso esta cámara (mouse.rs, `ahead`).
    used: (i64, i64),
}

struct State {
    on: bool,
    force_t: Option<f32>,
    log: bool,
    /// En un nivel (LEVEL.BIN).
    level: bool,
    /// Fotograma que se está montando (el siguiente `DrawOTag` lo cierra).
    building: u32,
    cam: Option<Cam>,
    cam_used: (i64, i64),
    used_next: (i64, i64),
    tags: Vec<Tag>,
    pos: Vec<[f32; 3]>,
    /// La etiqueta en curso: índice en `tags`.
    cur: Option<u16>,
    /// El fotograma que está guardando `DrawOTag`.
    rec: Option<Frame>,
    /// Los dos últimos fotogramas.
    frames: [Option<Frame>; 2],
    /// El de antes de esos dos (para el modo con retraso, `lag`).
    older: Option<Frame>,
    /// Pantallas de más de 60 Hz (`video::wait_until`): se enseña siempre una mezcla de los dos últimos fotogramas
    /// acabados, según el tiempo real desde que se enseñó el último; así se pueden pintar tantas imágenes intermedias
    /// como pida la pantalla. Cuesta un retrazado más de retraso.
    lag: bool,
    /// Cuándo se enseñó por primera vez el fotograma `shown.0`.
    shown_at: Option<std::time::Instant>,
    last_fill: Option<(i32, i32, i32, i32, u32)>,
    /// Fotograma enseñado y cuántas veces seguidas.
    shown: (u32, u32),
    zsum: (f64, f64),
}

static mut ST: Option<Box<State>> = None;
static mut DIAG: [f64; 6] = [0.0; 6];

fn st() -> &'static mut State {
    unsafe {
        let s = &mut *addr_of_mut!(ST);
        s.get_or_insert_with(|| {
            let on = std::env::var("MOH_INTERP").map_or(true, |v| v != "0");
            let force_t = std::env::var("MOH_INTERP_T").ok().and_then(|v| v.parse().ok());
            Box::new(State {
                on,
                force_t,
                log: std::env::var_os("MOH_INTERP_LOG").is_some(),
                level: false,
                building: 1,
                cam: None,
                cam_used: (0, 0),
                used_next: (0, 0),
                tags: Vec::new(),
                pos: Vec::new(),
                cur: None,
                rec: None,
                frames: [None, None],
                older: None,
                lag: false,
                shown_at: None,
                last_fill: None,
                shown: (0, 0),
                zsum: (0.0, 0.0),
            })
        })
    }
}

/// Se ha cargado el overlay `file`.
pub fn on_overlay(file: &str) {
    let s = st();
    s.level = s.on && file == "LEVEL.BIN";
    s.frames = [None, None];
    s.older = None;
    s.rec = None;
}

/// Pantallas de más de 60 Hz: más imágenes intermedias, con un retrazado más de retraso (video.rs).
pub fn set_lag(on: bool) {
    st().lag = on;
}

/// Se pintan imágenes intermedias según el tiempo real (`present_extra`).
pub fn lag() -> bool {
    let s = st();
    s.lag && active()
}

fn active() -> bool {
    let s = st();
    s.level && crate::gfx::active()
}

// ---------------------------------------------------------------------------------------------------------------
// Lo que dice el C (src/level/port_draw.h).

#[no_mangle]
pub extern "C" fn port_draw_tag(kind: i32, id: usize) {
    if !active() {
        return;
    }
    let s = st();
    if s.tags.len() >= u16::MAX as usize {
        s.cur = None;
        return;
    }
    s.cur = Some(s.tags.len() as u16);
    s.tags.push(Tag { kind: kind as u8, id, start: s.pos.len() as u32, count: 0 });
}

#[no_mangle]
pub unsafe extern "C" fn port_draw_camera(m: *const crate::psx::libgte::Matrix, proj: i32) {
    if !active() || m.is_null() {
        return;
    }
    let m = &*m;
    let r = m.m.map(|row| row.map(|v| v as f32 / 4096.0));
    let t = m.t.map(|v| v as f32);
    let s = st();
    s.cam = Some(Cam { r, t, h: proj as f32 });
    // La cámara que pinta un fotograma la puso el juego en el anterior: lleva el ratón gastado hasta entonces.
    s.cam_used = std::mem::replace(&mut s.used_next, crate::mouse::used());
}

/// El GTE ha proyectado un vértice: `c`, en el espacio de la cámara; `h`, `ofx`, `ofy`, como estaban.
pub fn note_vertex(c: [f64; 3], h: f64, ofx: f64, ofy: f64) -> V3 {
    if !active() {
        return V3::default();
    }
    let s = st();
    let Some(tag) = s.cur else { return V3::default() };
    let t = &mut s.tags[tag as usize];
    let ord = t.count;
    t.count += 1;
    let c = c.map(|v| v as f32);
    s.pos.push(c);
    V3 { frame: s.building, kind: t.kind, tag, ord, ord2: ord, k: 0.0, c, h: h as f32, of: [ofx as f32, ofy as f32] }
}

/// Lo 3D de un vértice vale para el fotograma que se está pintando.
pub fn current(v: &V3) -> bool {
    v.frame != 0 && v.frame == st().building
}

// ---------------------------------------------------------------------------------------------------------------
// Lo que pinta la GPU (psx/gpu.rs).

/// Un relleno fuera de una tabla (el fondo de `PutDrawEnv`).
pub fn note_fill(x: i32, y: i32, w: i32, h: i32, color: u32) {
    let s = st();
    if s.rec.is_none() {
        s.last_fill = Some((x, y, w, h, color));
    }
}

/// Empieza `DrawOTag`: si es la de un nivel, se guarda lo que se pinte. Devuelve si se guarda.
pub fn frame_begin(off: (i32, i32), area: (i32, i32, i32, i32), nodraw: bool) -> bool {
    if !active() {
        return false;
    }
    let s = st();
    if nodraw {
        // Rehaciendo fotogramas (rollback): lo guardado ya no es lo de antes del que se enseñará.
        s.frames = [None, None];
        s.older = None;
        return false;
    }
    let Some(cam) = s.cam else { return false };
    let bg = s.last_fill.filter(|f| f.0 <= area.0 && f.1 <= area.1 && f.0 + f.2 > area.2 && f.1 + f.3 > area.3);
    s.zsum = (0.0, 0.0);
    s.rec = Some(Frame {
        id: s.building,
        vsync: crate::psx::sys::vsync_count(),
        cam,
        off,
        area,
        bg,
        tags: std::mem::take(&mut s.tags),
        pos: std::mem::take(&mut s.pos),
        ok: true,
        used: s.cam_used,
        ..Default::default()
    });
    true
}

/// Acaba `DrawOTag`.
pub fn frame_end() {
    let s = st();
    let Some(mut f) = s.rec.take() else { return };
    f.zk = if s.zsum.1 > 0.0 { (s.zsum.0 / s.zsum.1) as f32 } else { 16.0 };
    if s.log {
        crate::log!(
            "interp: fotograma {} en ({}, {}), vsync {}, {} primitivas, {} etiquetas",
            f.id,
            f.area.0,
            f.area.1,
            f.vsync,
            f.ops.len(),
            f.tags.len()
        );
    }
    if s.log && f.id % 150 == 0 {
        unsafe { crate::log!("interp: triángulos 3D/mixtos/2D {:?}", *addr_of_mut!(DIAG)); *addr_of_mut!(DIAG) = [0.0; 6]; }
    }
    s.building += 1;
    s.cur = None;
    s.tags.clear();
    s.pos.clear();
    let slot = s.frames.iter().position(|o| o.as_ref().is_some_and(|o| (o.area.0, o.area.1) == (f.area.0, f.area.1)));
    let slot = slot.unwrap_or_else(|| {
        // El más viejo.
        match (&s.frames[0], &s.frames[1]) {
            (None, _) => 0,
            (_, None) => 1,
            (Some(a), Some(b)) => (a.id > b.id) as usize,
        }
    });
    if let Some(old) = s.frames[slot].replace(f) {
        s.older = Some(old);
    }
}

fn rec() -> Option<&'static mut Frame> {
    st().rec.as_mut()
}

pub fn rec_tris(m: &Mode, vs: &[Vert], v3: &[V3], entry: Option<u32>, persp: bool, anchor: Option<(V3, f32, f32)>) {
    let s = st();
    let Some(f) = s.rec.as_mut() else { return };
    if vs.is_empty() {
        return;
    }
    let start = f.verts.len() as u32;
    f.verts.extend_from_slice(vs);
    f.v3.extend_from_slice(v3);
    f.ops.push(Op::Tris { m: *m, start, n: vs.len() as u32, entry, persp, anchor });
    if s.log {
        if let Some(e) = entry.filter(|e| (2..=0x1FD).contains(e)) {
            for (t, t3) in vs.chunks(3).zip(v3.chunks(3)) {
                let n3 = t3.iter().filter(|v| v.kind != NONE).count();
                let area = ((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y)).abs() / 2.0;
                let k = if n3 == 3 { 0 } else if n3 == 0 { 2 } else { 1 };
                unsafe { (*addr_of_mut!(DIAG))[k] += 1.0 };
                unsafe { (*addr_of_mut!(DIAG))[3 + k] += area as f64 };
                if k == 1 && area > 2000.0 {
                    crate::log!("interp: mixto entrada {e:#x} área {area:.0} 3D {n3} tipos {:?} xy {:?}", t3.iter().map(|v| v.kind).collect::<Vec<_>>(), t.iter().map(|v| (v.x as i32, v.y as i32)).collect::<Vec<_>>());
                }
            }
        }
    }
    if let Some(e) = entry.filter(|e| (2..=0x1FD).contains(e)) {
        for v in v3 {
            if v.kind == WORLD {
                s.zsum.0 += (v.c[2] / e as f32) as f64;
                s.zsum.1 += 1.0;
                if f.of == [0.0, 0.0] {
                    f.of = v.of;
                }
            }
        }
    }
}

#[allow(clippy::too_many_arguments)]
pub fn rec_rect(m: &Mode, x: i32, y: i32, w: i32, h: i32, color: u32, uv: (i32, i32), entry: Option<u32>, at: Option<(V3, f32, f32)>) {
    if let Some(f) = rec() {
        f.ops.push(Op::Rect { m: *m, x, y, w, h, color, uv, entry, at });
    }
}

pub fn rec_line(m: &Mode, a: Vert, b: Vert, entry: Option<u32>) {
    if let Some(f) = rec() {
        f.ops.push(Op::Line { m: *m, a, b, entry });
    }
}

pub fn rec_fill(x: i32, y: i32, w: i32, h: i32, color: u32) {
    if let Some(f) = rec() {
        f.ops.push(Op::Fill { x, y, w, h, color });
    }
}

/// Algo que no se sabe repetir (una copia dentro de la VRAM): este fotograma no vale.
pub fn rec_abort() {
    if let Some(f) = rec() {
        f.ok = false;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// El intermedio.

/// Antes de enseñar la zona de pantalla que empieza en (x, y): si es un fotograma que ya se ha enseñado y el
/// siguiente está pintado, pinta encima el intermedio.
pub fn before_present(x: i32, y: i32) {
    if !active() || crate::psx::sys::resim() {
        return;
    }
    let s = st();
    let Some(ai) = s.frames.iter().position(|f| f.as_ref().is_some_and(|f| (f.area.0, f.area.1) == (x, y))) else {
        return;
    };
    let a = s.frames[ai].as_ref().unwrap();
    if s.shown.0 != a.id {
        s.shown = (a.id, 0);
        s.shown_at = Some(std::time::Instant::now());
        if s.force_t.is_none() && !s.lag {
            // La mira inmediata: si el ratón se ha movido desde que el juego pintó A, A otra vez con la vista girada.
            if a.ok && crate::mouse::ahead(a.used).is_some_and(|d| d != (0.0, 0.0)) {
                draw(a, a, 1.0, a.off);
            }
            return;
        }
    } else {
        s.shown.1 += 1;
    }
    if s.lag {
        draw_at(ai, s.shown.1.min(1) as f32);
        return;
    }
    let Some(b) = s.frames[1 - ai].as_ref() else { return };
    if b.id != a.id + 1 || !a.ok || !b.ok || b.vsync.wrapping_sub(a.vsync) > 6 {
        return;
    }
    let t = s.force_t.unwrap_or((s.shown.1 as f32 * 0.5).min(1.0));
    if s.log {
        let objs: Vec<&Tag> = b.tags.iter().filter(|t| t.kind == OBJ && t.count > 0).collect();
        let paired = objs.iter().filter(|t| a.tags.iter().any(|u| u.id == t.id && u.count == t.count)).count();
        crate::log!("interp: enseño {} → {} a {t}; objetos emparejados {paired} de {}", a.id, b.id, objs.len());
    }
    draw(a, b, t, a.off);
}

/// Con retraso (`lag`): pinta en la zona del fotograma A (`frames[ai]`, el que se enseña) cómo se ve `s` retrazados
/// después de enseñarlo: entre el anterior y A (a medio camino al enseñarlo, A entero un retrazado después) y luego
/// entre A y el siguiente, si ya está. Si falta alguno, A tal cual.
fn draw_at(ai: usize, s_: f32) {
    let s = st();
    let a = s.frames[ai].as_ref().unwrap();
    let ok = |p: &Frame, q: &Frame| q.id == p.id + 1 && p.ok && q.ok && q.vsync.wrapping_sub(p.vsync) <= 6;
    let prev = [s.frames[1 - ai].as_ref(), s.older.as_ref()].into_iter().flatten().find(|z| ok(z, a));
    let next = s.frames[1 - ai].as_ref().filter(|b| ok(a, b));
    if s_ >= 1.0 {
        if let Some(b) = next {
            draw(a, b, ((s_ - 1.0) * 0.5).min(0.5), a.off);
            return;
        }
    }
    if let Some(z) = prev {
        draw(z, a, (0.5 + s_ * 0.5).min(1.0), a.off);
    }
}

/// Entre dos retrazados (video.rs, pantallas de más de 60 Hz): vuelve a pintar el fotograma que está en la pantalla
/// según el tiempo real desde que se enseñó. Devuelve la esquina de su zona (lo que hay que enseñar: el juego puede
/// haber cambiado ya la pantalla al siguiente, que aún no se ha enseñado), o None si no ha pintado nada.
pub fn present_extra(period: f32) -> Option<(i32, i32)> {
    if !lag() || crate::psx::sys::resim() {
        return None;
    }
    let s = st();
    let id = s.shown.0;
    let ai = s.frames.iter().position(|f| f.as_ref().is_some_and(|f| f.id == id))?;
    let at = s.shown_at?;
    let el = at.elapsed().as_secs_f32() / period;
    draw_at(ai, el.clamp(0.0, 1.98));
    let a = s.frames[ai].as_ref().unwrap();
    Some((a.area.0, a.area.1))
}

type M3 = [[f32; 3]; 3];

fn mul(m: &M3, v: [f32; 3]) -> [f32; 3] {
    [0, 1, 2].map(|i| m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2])
}

fn sub(a: [f32; 3], b: [f32; 3]) -> [f32; 3] {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}

fn add(a: [f32; 3], b: [f32; 3]) -> [f32; 3] {
    [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
}

fn lerp3(a: [f32; 3], b: [f32; 3], t: f32) -> [f32; 3] {
    [0, 1, 2].map(|i| a[i] + (b[i] - a[i]) * t)
}

fn inverse(m: &M3) -> M3 {
    let [[a, b, c], [d, e, f], [g, h, i]] = *m;
    let det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    let k = if det.abs() > 1e-12 { 1.0 / det } else { 0.0 };
    [
        [(e * i - f * h) * k, (c * h - b * i) * k, (b * f - c * e) * k],
        [(f * g - d * i) * k, (a * i - c * g) * k, (c * d - a * f) * k],
        [(d * h - e * g) * k, (b * g - a * h) * k, (a * e - b * d) * k],
    ]
}

fn matmul(a: &M3, b: &M3) -> M3 {
    let mut r = [[0.0; 3]; 3];
    for (i, row) in r.iter_mut().enumerate() {
        for (j, v) in row.iter_mut().enumerate() {
            *v = (0..3).map(|k| a[i][k] * b[k][j]).sum();
        }
    }
    r
}

/// Una matriz de vista en escala de sus filas (la del juego las tiene escaladas) y giro (cuaternión).
fn split(r: &M3) -> ([f32; 3], [f32; 4]) {
    let mut s = r.map(|row| (row[0] * row[0] + row[1] * row[1] + row[2] * row[2]).sqrt().max(1e-9));
    let mut q: M3 = [0, 1, 2].map(|i| r[i].map(|v| v / s[i]));
    let det = q[0][0] * (q[1][1] * q[2][2] - q[1][2] * q[2][1]) - q[0][1] * (q[1][0] * q[2][2] - q[1][2] * q[2][0])
        + q[0][2] * (q[1][0] * q[2][1] - q[1][1] * q[2][0]);
    if det < 0.0 {
        q[1] = q[1].map(|v| -v);
        s[1] = -s[1];
    }
    (s, quat(&q))
}

fn quat(m: &M3) -> [f32; 4] {
    let tr = m[0][0] + m[1][1] + m[2][2];
    let q = if tr > 0.0 {
        let s = (tr + 1.0).sqrt() * 2.0;
        [0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s]
    } else if m[0][0] > m[1][1] && m[0][0] > m[2][2] {
        let s = (1.0 + m[0][0] - m[1][1] - m[2][2]).sqrt() * 2.0;
        [(m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s]
    } else if m[1][1] > m[2][2] {
        let s = (1.0 + m[1][1] - m[0][0] - m[2][2]).sqrt() * 2.0;
        [(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s]
    } else {
        let s = (1.0 + m[2][2] - m[0][0] - m[1][1]).sqrt() * 2.0;
        [(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s]
    };
    let n = q.iter().map(|v| v * v).sum::<f32>().sqrt();
    q.map(|v| v / n)
}

fn quat_mat(q: [f32; 4]) -> M3 {
    let [w, x, y, z] = q;
    [
        [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)],
        [2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)],
        [2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)],
    ]
}

fn slerp(a: [f32; 4], mut b: [f32; 4], t: f32) -> [f32; 4] {
    let mut d: f32 = (0..4).map(|i| a[i] * b[i]).sum();
    if d < 0.0 {
        b = b.map(|v| -v);
        d = -d;
    }
    let (ka, kb) = if d > 0.9995 {
        (1.0 - t, t)
    } else {
        let th = d.acos();
        let s = th.sin();
        (((1.0 - t) * th).sin() / s, (t * th).sin() / s)
    };
    let q = [0, 1, 2, 3].map(|i| a[i] * ka + b[i] * kb);
    let n = q.iter().map(|v| v * v).sum::<f32>().sqrt();
    q.map(|v| v / n)
}

/// La cámara a `t` entre `a` y `b`.
fn blend_cam(a: &Cam, b: &Cam, t: f32) -> Cam {
    let (sa, qa) = split(&a.r);
    let (sb, qb) = split(&b.r);
    let q = quat_mat(slerp(qa, qb, t));
    let s = lerp3(sa, sb, t);
    let r: M3 = [0, 1, 2].map(|i| q[i].map(|v| v * s[i]));
    // El ojo: e = -r⁻¹·t.
    let eye = |c: &Cam| mul(&inverse(&c.r), c.t).map(|v| -v);
    let e = lerp3(eye(a), eye(b), t);
    let tt = mul(&r, e).map(|v| -v);
    Cam { r, t: tt, h: a.h + (b.h - a.h) * t }
}

/// La cámara `b` girada `yaw` y `pitch` (unidades de ángulo del juego: 4096 por vuelta, en 16.16), con el ojo y la H de
/// `at`. El rumbo, alrededor de la vertical del mundo; el cabeceo, alrededor del eje horizontal de la cámara.
fn turn(b: &Cam, at: &Cam, yaw: f32, pitch: f32) -> Cam {
    let k = std::f32::consts::TAU / (4096.0 * 65536.0);
    let (ay, ap) = (yaw * k * YAW_SIGN, pitch * k * PITCH_SIGN);
    let (s, _) = split(&b.r);
    let q: M3 = [0, 1, 2].map(|i| b.r[i].map(|v| v / s[i]));
    let (cy, sy) = (ay.cos(), ay.sin());
    let ry: M3 = [[cy, 0.0, sy], [0.0, 1.0, 0.0], [-sy, 0.0, cy]];
    let (cp, sp) = (ap.cos(), ap.sin());
    let rx: M3 = [[1.0, 0.0, 0.0], [0.0, cp, -sp], [0.0, sp, cp]];
    let g = matmul(&rx, &matmul(&q, &ry));
    let r: M3 = [0, 1, 2].map(|i| g[i].map(|v| v * s[i]));
    let eye = mul(&inverse(&at.r), at.t).map(|v| -v);
    Cam { r, t: mul(&r, eye).map(|v| -v), h: at.h }
}

/// El giro adelantado, sin pasar de lo que el juego ha dibujado más allá de los bordes (el margen de vista,
/// extras.rs): el ángulo entre el borde de la pantalla y el del margen, con la H de `cam`. Sin el margen, entero.
fn ahead_limit(cam: &Cam, yaw: f32, pitch: f32) -> (f32, f32) {
    let Some((mx, my)) = crate::extras::view_margin() else {
        return (yaw, pitch);
    };
    let h = cam.h.max(1.0);
    // En panorámico el GTE estrecha la X a 3/4: el borde de la pantalla está más lejos en ángulo.
    let sx = if crate::gfx::wide() { 0.75 } else { 1.0 };
    let edge = |half: f32, m: f32, s: f32| ((half + m) / (h * s)).atan() - (half / (h * s)).atan();
    let unit = 4096.0 * 65536.0 / std::f32::consts::TAU;
    let (ly, lp) = (edge(256.0, mx as f32, sx) * unit, edge(120.0, my as f32, 1.0) * unit);
    (soft_limit(yaw, ly * 0.9), soft_limit(pitch, lp * 0.9))
}

/// `x` hasta el 70 % de `lim` y, de ahí, frenando suave hasta `lim` sin llegar: con un tope en seco, al girar muy
/// rápido la imagen se paraba hasta el siguiente fotograma del juego y parecía que la cámara se atascaba.
fn soft_limit(x: f32, lim: f32) -> f32 {
    let knee = lim * 0.7;
    let a = x.abs();
    if a <= knee || lim <= 0.0 {
        return x;
    }
    let rest = lim - knee;
    (knee + rest * ((a - knee) / rest).tanh()).copysign(x)
}

const YAW_SIGN: f32 = -1.0;
const PITCH_SIGN: f32 = -1.0;

/// Lo que hace falta para pasar posiciones de A y B al intermedio.
struct Ctx<'a> {
    a: &'a Frame,
    b: &'a Frame,
    t: f32,
    cam: Cam,
    ra_inv: M3,
    rb_inv: M3,
    /// Giro de B al intermedio (para el cielo).
    rot_b: M3,
    /// Etiquetas de A por objeto.
    a_tags: HashMap<usize, usize>,
    wide: bool,
    /// Dónde se pinta: el desplazamiento de la zona de dibujo de destino.
    to: (i32, i32),
}

const Z_NEAR: f32 = 8.0;

impl Ctx<'_> {
    /// La posición en el espacio de la cámara intermedia de un vértice de B (o de A, `from_a`) y su H.
    fn place(&self, v: &V3, from_a: bool) -> ([f32; 3], f32) {
        let (f, inv) = if from_a { (self.a, &self.ra_inv) } else { (self.b, &self.rb_inv) };
        let hk = if f.cam.h > 0.0 { self.cam.h / f.cam.h } else { 1.0 };
        let world = |c: [f32; 3], inv: &M3, cam: &Cam| mul(inv, sub(c, cam.t));
        let to_cam = |w: [f32; 3]| add(mul(&self.cam.r, w), self.cam.t);
        match v.kind {
            WORLD => (to_cam(world(v.c, inv, &f.cam)), v.h * hk),
            SKY => (mul(&self.rot_b, v.c), v.h * hk),
            OBJ | VIEW if !from_a => {
                let tb = &self.b.tags[v.tag as usize];
                let other = self.a_tags.get(&tb.id).map(|&i| &self.a.tags[i]).filter(|ta| ta.count == tb.count && v.ord < ta.count && v.ord2 < ta.count);
                let ca = other.map(|ta| {
                    let p = self.a.pos[(ta.start + v.ord) as usize];
                    if v.k == 0.0 { p } else { lerp3(p, self.a.pos[(ta.start + v.ord2) as usize], v.k) }
                });
                if v.kind == VIEW {
                    (ca.map_or(v.c, |ca| lerp3(ca, v.c, self.t)), v.h)
                } else {
                    let wb = world(v.c, inv, &self.b.cam);
                    let w = ca.map_or(wb, |ca| lerp3(world(ca, &self.ra_inv, &self.a.cam), wb, self.t));
                    (to_cam(w), v.h * hk)
                }
            }
            VIEW => (v.c, v.h),
            _ => (to_cam(world(v.c, inv, &f.cam)), v.h * hk),
        }
    }

    fn project(&self, c: [f32; 3], h: f32, of: [f32; 2], off: (i32, i32)) -> (f32, f32) {
        let k = h / c[2];
        let kx = if self.wide { k * 0.75 } else { k };
        (of[0] + c[0] * kx + off.0 as f32, of[1] + c[1] * k + off.1 as f32)
    }

    /// Cuánto se mueve en pantalla lo 2D de la entrada `entry` en (x, y) (sin el desplazamiento de dibujo).
    fn shift_2d(&self, x: f32, y: f32, entry: Option<u32>) -> (f32, f32) {
        let Some(e) = entry.filter(|e| (2..=0x1FD).contains(e)) else { return (0.0, 0.0) };
        let b = self.b;
        let h = b.cam.h.max(1.0);
        let z = (e as f32 * b.zk).max(Z_NEAR * 4.0);
        let (sx, sy) = (x - b.off.0 as f32 - b.of[0], y - b.off.1 as f32 - b.of[1]);
        let kx = if self.wide { 0.75 } else { 1.0 };
        let c = [sx * z / (h * kx), sy * z / h, z];
        let v = V3 { kind: WORLD, c, h, of: b.of, ..Default::default() };
        let (c2, h2) = self.place(&v, false);
        if c2[2] < Z_NEAR {
            return (0.0, 0.0);
        }
        let (nx, ny) = self.project(c2, h2, b.of, (0, 0));
        (nx - (sx + b.of[0]), ny - (sy + b.of[1]))
    }

    /// Cuánto se mueve en pantalla el punto (x, y) del cielo de B (`v`, un vértice del cielo, da su centro y su H): solo
    /// el giro, sin la traslación; da igual a qué distancia.
    fn turned(&self, v: &V3, x: f32, y: f32) -> (f32, f32) {
        let b = self.b;
        let kx = if self.wide { 0.75 } else { 1.0 };
        let (sx, sy) = (x - b.off.0 as f32 - v.of[0], y - b.off.1 as f32 - v.of[1]);
        let c = mul(&self.rot_b, [sx / (v.h * kx), sy / v.h, 1.0]);
        if c[2] < 0.01 {
            return (0.0, 0.0);
        }
        let (nx, ny) = self.project(c, v.h, v.of, b.off);
        (nx - x, ny - y)
    }

    /// Cuánto se mueve en pantalla el punto 3D `v` de B, que cayó en (x, y). None si queda detrás de la cámara, o si
    /// es un punto del escenario o de un objeto muy lejos de la profundidad de la entrada `entry` (un vértice cualquiera
    /// que cayó en el mismo píxel, no el del sprite: los sprites van como mucho unas 50 entradas por delante).
    fn moved(&self, v: &V3, x: f32, y: f32, entry: Option<u32>) -> Option<(f32, f32)> {
        if v.kind != SKY {
            let e = entry.filter(|e| (2..=0x1FD).contains(e))? as f32;
            let z = e * self.b.zk;
            if self.b.zk > 0.0 && (v.c[2] < z * 0.5 || v.c[2] > z * 2.0 + 1024.0) {
                return None;
            }
        }
        let (c, h) = self.place(v, false);
        if c[2] < Z_NEAR {
            return None;
        }
        let (nx, ny) = self.project(c, h, v.of, self.b.off);
        Some((nx - x, ny - y))
    }
}

/// Pinta el intermedio de `a` a `b` en el sitio de `a`.
fn draw(a: &Frame, b: &Frame, t: f32, to: (i32, i32)) {
    let ra_inv = inverse(&a.cam.r);
    let rb_inv = inverse(&b.cam.r);
    let mut cam = blend_cam(&a.cam, &b.cam, t);
    // La mira inmediata: con el modo ratón, el giro es siempre el de B (el último que ha hecho el juego) más lo que el
    // ratón se ha movido desde entonces, sin quedarse a medio camino entre A y B; la posición sí va a medio camino.
    if let Some((yaw, pitch)) = crate::mouse::ahead(b.used) {
        let (yaw, pitch) = ahead_limit(&b.cam, yaw, pitch);
        cam = turn(&b.cam, &cam, yaw, pitch);
    }
    let rot_b = matmul(&cam.r, &rb_inv);
    let a_tags = a.tags.iter().enumerate().filter(|(_, t)| t.kind == OBJ || t.kind == VIEW).map(|(i, t)| (t.id, i)).collect();
    let cx = Ctx { a, b, t, cam, ra_inv, rb_inv, rot_b, a_tags, wide: crate::gfx::wide(), to };
    let d = (to.0 - b.off.0, to.1 - b.off.1);
    let mv = |m: &Mode| {
        let mut m = *m;
        m.area = (m.area.0 + d.0, m.area.1 + d.1, m.area.2 + d.0, m.area.3 + d.1);
        m
    };
    crate::gfx::begin_draw();
    if let Some((x, y, w, h, c)) = b.bg {
        crate::gfx::fill(x + d.0, y + d.1, w, h, c);
    }
    let mut gap_done = false;
    let mut rebuilt = HashMap::new();
    let mut seen = HashMap::new();
    let mut cracks = (0u32, 0u32);
    let mut out = Vec::with_capacity(64);
    for op in &b.ops {
        let entry = match op {
            Op::Tris { entry, .. } | Op::Rect { entry, .. } | Op::Line { entry, .. } => *entry,
            Op::Fill { .. } => None,
        };
        if !gap_done && entry.is_some_and(|e| e <= 0x1FD) {
            gap_done = true;
            gap_fill(&cx);
        }
        match op {
            Op::Tris { m, start, n, entry, persp, anchor } => {
                let (s, n) = (*start as usize, *n as usize);
                let (vs, v3) = (&b.verts[s..s + n], &b.v3[s..s + n]);
                out.clear();
                let any3d = v3.iter().any(|v| v.kind != NONE);
                let world = entry.is_some_and(|e| (1..=0x1FD).contains(&e));
                // La luna (entrada 0x1FE), con el cielo.
                // Entera, girada con el cielo desde su centro: su cuarto vértice se hace en 2D y los otros no siempre
                // se encuentran en la tabla; rehechos uno a uno, alguno caía en el de otra cosa y la luna se estiraba.
                let sky = entry.filter(|&e| e >= 0x1FE).and_then(|_| v3.iter().find(|v| v.kind == SKY));
                if let Some((dx, dy)) = anchor.and_then(|(v, x, y)| cx.moved(&v, x, y, *entry)) {
                    out.extend(vs.iter().map(|v| Vert { x: v.x + d.0 as f32 + dx, y: v.y + d.1 as f32 + dy, ..*v }));
                } else if let Some(sv) = sky {
                    let (sx, sy) = vs.iter().fold((0.0, 0.0), |(x, y), v| (x + v.x, y + v.y));
                    let (dx, dy) = cx.turned(sv, sx / n as f32, sy / n as f32);
                    out.extend(vs.iter().map(|v| Vert { x: v.x + d.0 as f32 + dx, y: v.y + d.1 as f32 + dy, ..*v }));
                } else if (any3d || (*persp && entry.is_some_and(|e| (2..=0x1FD).contains(&e)))) && world {
                    for (tri, tri3) in vs.as_chunks::<3>().0.iter().zip(v3.as_chunks::<3>().0) {
                        let tri3 = complete(b, tri, tri3, *persp, cx.wide, &mut rebuilt);
                        let p = [0, 1, 2].map(|i| cx.place(&tri3[i], false));
                        if st().log {
                            for i in 0..3 {
                                if p[i].0[2] >= Z_NEAR {
                                    let q = cx.project(p[i].0, p[i].1, tri3[i].of, cx.to);
                                    let key = (tri[i].x.to_bits(), tri[i].y.to_bits(), m.zbuf.is_some());
                                    let e = seen.entry(key).or_insert(q);
                                    cracks.1 += 1;
                                    if (e.0 - q.0).abs() > 0.01 || (e.1 - q.1).abs() > 0.01 {
                                        cracks.0 += 1;
                                    }
                                }
                            }
                        }
                        emit(&cx, tri, &p, &tri3, *persp, cx.to, &mut out);
                    }
                } else {
                    // 2D (o a medias): movido entero con la cámara.
                    let (sx, sy) = vs.iter().fold((0.0, 0.0), |(x, y), v| (x + v.x, y + v.y));
                    let (dx, dy) = cx.shift_2d(sx / n as f32, sy / n as f32, *entry);
                    out.extend(vs.iter().map(|v| Vert { x: v.x + d.0 as f32 + dx, y: v.y + d.1 as f32 + dy, ..*v }));
                }
                crate::gfx::triangles(&mv(m), &out);
            }
            Op::Rect { m, w, h, color, uv, entry, at: Some((v, ax, ay)), .. } => {
                // Una estrella: en su sitio de verdad, sin redondear (si no, temblaba al girar).
                let (dx, dy) = cx.moved(v, *ax, *ay, *entry).unwrap_or((0.0, 0.0));
                let (x0, y0) = (*ax + d.0 as f32 + dx, *ay + d.1 as f32 + dy);
                crate::gfx::rect_f(&mv(m), x0, y0, *w as f32, *h as f32, *color, *uv);
            }
            Op::Rect { m, x, y, w, h, color, uv, entry, at: None } => {
                let (dx, dy) = cx.shift_2d(*x as f32 + *w as f32 / 2.0, *y as f32 + *h as f32 / 2.0, *entry);
                let (x, y) = (x + d.0 + dx.round() as i32, y + d.1 + dy.round() as i32);
                crate::gfx::rect(&mv(m), x, y, *w, *h, *color, *uv);
            }
            Op::Line { m, a: p, b: q, entry } => {
                let (dx, dy) = cx.shift_2d((p.x + q.x) / 2.0, (p.y + q.y) / 2.0, *entry);
                let sh = |v: &Vert| Vert { x: v.x + d.0 as f32 + dx, y: v.y + d.1 as f32 + dy, ..*v };
                crate::gfx::line(&mv(m), sh(p), sh(q));
            }
            Op::Fill { x, y, w, h, color } => crate::gfx::fill(x + d.0, y + d.1, *w, *h, *color),
        }
    }
    crate::gfx::end_draw(false);
    if st().log && cracks.0 > 0 {
        crate::log!("interp: grietas {} de {} vértices en {} → {}", cracks.0, cracks.1, a.id, b.id);
    }
}

/// Los vértices de un triángulo de B de los que el GTE no dejó lo 3D (la tabla de `gfx::note_sxy` no los encontró:
/// cerca y fuera de la pantalla, muchos caen en el mismo valor recortado), rehechos desde su posición en pantalla y su
/// profundidad (la de la primitiva si va con perspectiva; si no, la media de los que sí se saben), como los de su
/// mismo triángulo. Sin emparejar con A (`ord` fuera de rango).
#[allow(clippy::type_complexity)]
fn complete(b: &Frame, tri: &[Vert; 3], v3: &[V3; 3], persp: bool, wide: bool, rebuilt: &mut HashMap<(u32, u32), V3>) -> [V3; 3] {
    let known: Vec<&V3> = v3.iter().filter(|v| v.kind != NONE).collect();
    let mean_z = if known.is_empty() { None } else { Some(known.iter().map(|v| v.c[2]).sum::<f32>() / known.len() as f32) };
    let sib = known.first().copied();
    [0, 1, 2].map(|i| {
        if v3[i].kind != NONE {
            return v3[i];
        }
        // El mismo vértice en todos los polígonos que lo comparten (si no, grietas).
        let key = (tri[i].x.to_bits(), tri[i].y.to_bits());
        if let Some(v) = rebuilt.get(&key) {
            return *v;
        }
        let (kind, tag, h, of) = sib.map_or((WORLD, 0, b.cam.h, b.of), |s| (s.kind, s.tag, s.h, s.of));
        let z = if persp && tri[i].w.is_finite() && tri[i].w > 0.0 { tri[i].w } else { mean_z.unwrap_or(1.0) };
        let kx = if wide { 0.75 } else { 1.0 };
        let (px, py) = (tri[i].x - b.off.0 as f32 - of[0], tri[i].y - b.off.1 as f32 - of[1]);
        let c = [px * z / (h * kx), py * z / h, z];
        let v = V3 { frame: b.id, kind, tag, ord: u32::MAX, ord2: u32::MAX, k: 0.0, c, h, of };
        rebuilt.insert(key, v);
        v
    })
}

/// El escenario de A, opaco, con la cámara intermedia.
fn gap_fill(cx: &Ctx) {
    let a = cx.a;
    let d = (cx.to.0 - a.off.0, cx.to.1 - a.off.1);
    let mut out = Vec::with_capacity(64);
    for op in &a.ops {
        let Op::Tris { m, start, n, persp, .. } = op else { continue };
        if m.semi.is_some() || m.zbuf.is_none() {
            continue;
        }
        let (s, n) = (*start as usize, *n as usize);
        let (vs, v3) = (&a.verts[s..s + n], &a.v3[s..s + n]);
        if !v3.iter().all(|v| v.kind == WORLD) {
            continue;
        }
        out.clear();
        for (tri, tri3) in vs.as_chunks::<3>().0.iter().zip(v3.as_chunks::<3>().0) {
            let p = [0, 1, 2].map(|i| cx.place(&tri3[i], true));
            emit(cx, tri, &p, tri3, *persp, cx.to, &mut out);
        }
        let mut m = *m;
        m.area = (m.area.0 + d.0, m.area.1 + d.1, m.area.2 + d.0, m.area.3 + d.1);
        // Detrás de todo lo de B (la holgura de una entrada muy lejana): solo tapa los huecos y nunca gana a lo que B
        // sí pinta (lo de A a medio camino no siempre cae bien: se colaba por delante y dejaba trozos negros).
        m.zbuf = Some(GAP_ENTRY);
        crate::gfx::triangles(&m, &out);
    }
}

/// Un triángulo en el espacio de la cámara intermedia, recortado por el plano cercano y proyectado.
fn emit(cx: &Ctx, tri: &[Vert], p: &[([f32; 3], f32); 3], v3: &[V3], persp: bool, off: (i32, i32), out: &mut Vec<Vert>) {
    // (posición, h, centro, vértice)
    let mut poly: Vec<([f32; 3], f32, [f32; 2], Vert)> = Vec::with_capacity(4);
    let verts: [([f32; 3], f32, [f32; 2], Vert); 3] = [0, 1, 2].map(|i| (p[i].0, p[i].1, v3[i].of, tri[i]));
    if verts.iter().all(|v| v.0[2] >= Z_NEAR) {
        poly.extend_from_slice(&verts);
    } else {
        for i in 0..3 {
            let (cur, nxt) = (&verts[i], &verts[(i + 1) % 3]);
            let (ic, inx) = (cur.0[2] >= Z_NEAR, nxt.0[2] >= Z_NEAR);
            if ic {
                poly.push(*cur);
            }
            if ic != inx {
                let k = (Z_NEAR - cur.0[2]) / (nxt.0[2] - cur.0[2]);
                let lf = |a: f32, b: f32| a + (b - a) * k;
                let col = |a: u32, b: u32| {
                    (0..3).fold(0u32, |acc, s| {
                        let ca = ((a >> (s * 8)) & 0xFF) as f32;
                        let cb = ((b >> (s * 8)) & 0xFF) as f32;
                        acc | ((lf(ca, cb).round() as u32).min(255) << (s * 8))
                    })
                };
                let v = Vert {
                    x: 0.0,
                    y: 0.0,
                    color: col(cur.3.color, nxt.3.color),
                    u: lf(cur.3.u, nxt.3.u),
                    v: lf(cur.3.v, nxt.3.v),
                    w: 1.0,
                    c: [0, 1, 2].map(|i| lf(cur.3.c[i], nxt.3.c[i])),
                };
                poly.push((lerp3(cur.0, nxt.0, k), lf(cur.1, nxt.1), [lf(cur.2[0], nxt.2[0]), lf(cur.2[1], nxt.2[1])], v));
            }
        }
        if poly.len() < 3 {
            return;
        }
    }
    let pv: Vec<Vert> = poly
        .iter()
        .map(|(c, h, of, v)| {
            let (x, y) = cx.project(*c, *h, *of, off);
            Vert { x, y, w: if persp { c[2] } else { 1.0 }, ..*v }
        })
        .collect();
    for i in 1..pv.len() - 1 {
        out.extend_from_slice(&[pv[0], pv[i], pv[i + 1]]);
    }
}
