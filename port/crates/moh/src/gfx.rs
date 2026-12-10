//! El renderizador por GPU, visto desde moh.exe: carga moh_gfx.dll (crates/moh_gfx, wgpu) y le pasa lo que pinta la
//! GPU por software.
//!
//! La GPU por software (`psx::gpu`) sigue siendo la que manda: pinta la VRAM de 1024×512 que ve el juego (la huella de
//! las grabaciones, `StoreImage`, las texturas). La DLL solo mira: cada primitiva que aquella pinta se pinta también
//! allí, en una VRAM `MOH_SCALE` veces más grande, y la ventana enseña la zona de pantalla de esa. Nada de lo que hace
//! vuelve al juego, así que una partida grabada se repite igual con un renderizador que con el otro.
//!
//! Aquí se queda lo que tiene que ir deprisa o que mira el juego: las filas de la VRAM que han cambiado (`mark_rows`,
//! para que la DLL suba solo esas) y la precisión de subpíxel. El GTE apunta en una tabla la posición exacta de cada
//! vértice que proyecta (`note_sxy`), y al dibujar se busca por el valor entero que llegó en la primitiva
//! (`polygon_pos`). Si no está (un vértice que no salió del GTE), se usa el entero. Cuando varios vértices dan el mismo
//! entero, se elige el que se proyectó junto a los demás del polígono. Con su profundidad, la tarjeta pinta las
//! texturas con corrección de perspectiva.
//!
//! `MOH_RENDER=soft` usa la ventana por software (la VRAM tal cual, como en la fase 4) y `MOH_SCALE=n` (1-8, 4 por
//! defecto) elige la escala. Si falta la DLL o no hay GPU que valga, también la ventana por software.

#[path = "../../moh_gfx/src/api.rs"]
#[allow(dead_code)]
mod api;

use crate::video::{VRAM, VRAM_H, VRAM_W};
pub use api::Vert;
use std::ptr::addr_of_mut;

/// Cómo se pinta una primitiva: lo que la GPU tenía puesto al recibirla.
#[derive(Clone, Copy)]
pub struct Mode {
    /// Área de dibujo, inclusiva.
    pub area: (i32, i32, i32, i32),
    /// CLUT, página (x, y) y profundidad (0 4 bits, 1 8, 2 15).
    pub tex: Option<(u32, i32, i32, u32)>,
    /// Palabra E2 (sin la orden).
    pub win: u32,
    /// Semitransparencia: el modo (0-3).
    pub semi: Option<u32>,
    /// Textura sin modular por el color.
    pub raw: bool,
    /// 2D con el panorámico puesto.
    pub hud: bool,
    /// Entrada de la tabla de ordenación, si va con búfer de profundidad (ver `api::Mode::zbuf`).
    pub zbuf: Option<u32>,
    /// Niebla por píxel (fog.rs): los colores de los vértices vienen sin ella.
    pub fog: Option<crate::fog::Curve>,
    /// La luz de un fogonazo (light.rs): posición en el espacio de la cámara y fuerza.
    pub light: Option<[f32; 4]>,
}

impl Mode {
    fn api(&self) -> api::Mode {
        let (clut, tpx, tpy, depth) = self.tex.unwrap_or_default();
        api::Mode {
            area: [self.area.0, self.area.1, self.area.2, self.area.3],
            textured: self.tex.is_some() as u32,
            clut,
            tpx,
            tpy,
            depth,
            win: self.win,
            semi: self.semi.map_or(-1, |a| a as i32),
            raw: self.raw as u32,
            hud: self.hud as u32,
            zbuf: self.zbuf.map_or(-1, |e| e as i32),
            fog: self.fog.map_or([0.0; 3], |f| [f.a, f.b, f.c]),
            fog_color: self.fog.map_or(0, |f| f.color | 1 << 24),
            light: self.light.unwrap_or([0.0; 4]),
        }
    }
}

/// Qué enseñar: la zona de pantalla (en píxeles de la VRAM de la consola), o la VRAM entera.
pub struct Show {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub rgb24: bool,
    pub enabled: bool,
    pub vram: bool,
}

impl Show {
    fn api(&self) -> api::Show {
        api::Show {
            x: self.x,
            y: self.y,
            w: self.w,
            h: self.h,
            rgb24: self.rgb24 as u32,
            enabled: self.enabled as u32,
            vram: self.vram as u32,
            wide: stretched(wide() && !self.vram && crate::psx::gpu::shows_scene(self.x, self.y)) as u32,
        }
    }
}

/// Si la ventana estira a 16:9 lo que enseña (apunta en el registro cuándo cambia).
fn stretched(on: bool) -> bool {
    use std::sync::atomic::{AtomicBool, Ordering};
    static LAST: AtomicBool = AtomicBool::new(false);
    if LAST.swap(on, Ordering::Relaxed) != on {
        crate::log!("panorámico: {} en el retrazado {}", if on { "16:9" } else { "4:3" }, crate::psx::sys::vsync_count());
    }
    on
}

/// Las funciones de la DLL.
struct Dll {
    triangles: unsafe extern "C" fn(*const api::Mode, *const Vert, usize),
    rect: unsafe extern "C" fn(*const api::Mode, i32, i32, i32, i32, u32, i32, i32),
    line: unsafe extern "C" fn(*const api::Mode, Vert, Vert),
    fill: extern "C" fn(i32, i32, i32, i32, u32),
    copy: extern "C" fn(i32, i32, i32, i32, i32, i32),
    upload: extern "C" fn(i32, i32, i32, i32),
    begin_draw: extern "C" fn(),
    end_draw: extern "C" fn(),
    present: unsafe extern "C" fn(*const api::Show, u32, u32),
    capture: unsafe extern "C" fn(*const api::Show, *mut u32, usize, *mut u32, *mut u32) -> u32,
}

static mut DLL: Option<Dll> = None;
/// La escala que ha puesto la DLL.
static mut SCALE: usize = 1;

fn dll() -> Option<&'static Dll> {
    unsafe { (*addr_of_mut!(DLL)).as_ref() }
}

pub fn active() -> bool {
    dll().is_some()
}

extern "system" {
    fn LoadLibraryW(name: *const u16) -> isize;
    fn GetProcAddress(module: isize, name: *const u8) -> *const ();
}

extern "C" fn dll_log(p: *const u8, n: usize) {
    let s = unsafe { std::slice::from_raw_parts(p, n) };
    crate::log!("{}", String::from_utf8_lossy(s));
}

/// Abre el renderizador sobre la ventana; si no puede, se queda la ventana por software.
pub fn init(window: &impl raw_window_handle::HasWindowHandle) {
    if std::env::var("MOH_RENDER").is_ok_and(|v| v.eq_ignore_ascii_case("soft")) {
        crate::log!("gfx: MOH_RENDER=soft, la ventana la pinta la GPU por software");
        return;
    }
    let Some(dir) = std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.to_path_buf())) else {
        return;
    };
    let path = dir.join("moh_gfx.dll");
    let wide: Vec<u16> = path.as_os_str().to_string_lossy().encode_utf16().chain([0]).collect();
    let module = unsafe { LoadLibraryW(wide.as_ptr()) };
    if module == 0 {
        crate::log!("gfx: no puedo cargar {}; la ventana la pinta la GPU por software", path.display());
        return;
    }
    let sym = |name: &str| {
        let c: Vec<u8> = name.bytes().chain([0]).collect();
        let p = unsafe { GetProcAddress(module, c.as_ptr()) };
        if p.is_null() {
            crate::log!("gfx: a moh_gfx.dll le falta {name}");
        }
        p
    };
    let names = [
        "gfx_init",
        "gfx_triangles",
        "gfx_rect",
        "gfx_line",
        "gfx_fill",
        "gfx_copy",
        "gfx_upload",
        "gfx_begin_draw",
        "gfx_end_draw",
        "gfx_present",
        "gfx_capture",
    ];
    let p: Vec<*const ()> = names.iter().map(|n| sym(n)).collect();
    if p.iter().any(|p| p.is_null()) {
        return;
    }
    let raw_window_handle::RawWindowHandle::Win32(h) = (match window.window_handle() {
        Ok(h) => h.as_raw(),
        Err(e) => {
            crate::log!("gfx: la ventana no da su HWND ({e})");
            return;
        }
    }) else {
        return;
    };
    let scale = match std::env::var("MOH_SCALE").ok().and_then(|v| v.parse::<u32>().ok()) {
        Some(s) if s > 0 => s.clamp(1, 8),
        _ => auto_scale(),
    };
    let init = api::Init {
        version: api::API_VERSION,
        hwnd: h.hwnd.get(),
        hinstance: h.hinstance.map_or(0, |i| i.get()),
        scale,
        vram: addr_of_mut!(VRAM) as *const u16,
        dirty: addr_of_mut!(DIRTY) as *mut u64,
        log: dll_log,
    };
    unsafe {
        let gfx_init: unsafe extern "C" fn(*const api::Init) -> u32 = std::mem::transmute(p[0]);
        let scale = gfx_init(&init);
        if scale == 0 {
            crate::log!("gfx: la ventana la pinta la GPU por software");
            return;
        }
        *addr_of_mut!(DLL) = Some(Dll {
            triangles: std::mem::transmute(p[1]),
            rect: std::mem::transmute(p[2]),
            line: std::mem::transmute(p[3]),
            fill: std::mem::transmute(p[4]),
            copy: std::mem::transmute(p[5]),
            upload: std::mem::transmute(p[6]),
            begin_draw: std::mem::transmute(p[7]),
            end_draw: std::mem::transmute(p[8]),
            present: std::mem::transmute(p[9]),
            capture: std::mem::transmute(p[10]),
        });
        PX = Box::into_raw(vec![Px { key: 0, gen: 0, seq: 0, x: 0.0, y: 0.0, w: 0.0, odd: false, h: 0.0, v3: crate::interp::V3::default() }; PX_SIZE].into_boxed_slice())
            as *mut [Px; PX_SIZE];
        // MOH_SUBPIXEL=0: los vértices en píxeles enteros, como en la consola (tiemblan al moverse).
        PX_ON = std::env::var("MOH_SUBPIXEL").map_or(true, |v| v != "0");
        // Texturas con corrección de perspectiva; MOH_PERSPECTIVE=0 las interpola en línea recta, como la consola.
        PERSPECTIVE = PX_ON && std::env::var("MOH_PERSPECTIVE").map_or(true, |v| v != "0");
        SCALE = scale as usize;
        if std::env::var_os("MOH_PERSP_STATS").is_some() {
            STATS = Some([0; 12]);
        }
    }
}

#[link(name = "user32")]
extern "system" {
    fn GetSystemMetrics(index: i32) -> i32;
}

/// La escala por defecto: que la pantalla de la consola (240 líneas) salga al menos al doble de las de la pantalla del
/// PC, para que al reducirla los bordes queden suavizados (de 4 a 8; la DLL la baja si la tarjeta no da para tanto).
fn auto_scale() -> u32 {
    let cy = unsafe { GetSystemMetrics(1) }.max(480) as u32; // SM_CYSCREEN
    (cy * 2).div_ceil(240).clamp(4, 8)
}

// ---------------------------------------------------------------------------------------------------------------
// Lo que llama la GPU por software (psx::gpu) después de pintar lo mismo en la VRAM.

pub fn triangles(m: &Mode, vs: &[Vert]) {
    if let Some(d) = dll() {
        if !vs.is_empty() {
            unsafe { (d.triangles)(&m.api(), vs.as_ptr(), vs.len()) };
        }
    }
}

/// Un rectángulo o sprite: (x, y) arriba a la izquierda, con su textura desde (u, v).
pub fn rect(m: &Mode, x: i32, y: i32, w: i32, h: i32, color: u32, uv: (i32, i32)) {
    if let Some(d) = dll() {
        unsafe { (d.rect)(&m.api(), x, y, w, h, color, uv.0, uv.1) };
    }
}

/// Un rectángulo en una posición de subpíxel (las estrellas: interp.rs y gpu.rs), como dos triángulos.
pub fn rect_f(m: &Mode, x: f32, y: f32, w: f32, h: f32, color: u32, uv: (i32, i32)) {
    let (u, v) = (uv.0 as f32, uv.1 as f32);
    let p = |dx: f32, dy: f32| Vert { x: x + dx, y: y + dy, color, u: u + dx, v: v + dy, w: 1.0, c: [0.0; 3] };
    let (a, b, c, d) = (p(0.0, 0.0), p(w, 0.0), p(0.0, h), p(w, h));
    triangles(m, &[a, b, c, b, d, c]);
}

/// Una línea de un píxel de la consola de ancho.
pub fn line(m: &Mode, a: Vert, b: Vert) {
    if let Some(d) = dll() {
        unsafe { (d.line)(&m.api(), a, b) };
    }
}

/// Relleno (0x02, `ClearImage`, el fondo de `PutDrawEnv`).
pub fn fill(x: i32, y: i32, w: i32, h: i32, color: u32) {
    crate::interp::note_fill(x, y, w, h, color);
    if let Some(d) = dll() {
        (d.fill)(x, y, w, h, color);
    }
}

/// `MoveImage`.
pub fn copy(sx: i32, sy: i32, w: i32, h: i32, dx: i32, dy: i32) {
    if let Some(d) = dll() {
        (d.copy)(sx, sy, w, h, dx, dy);
    }
}

/// Lo que se ha subido a la VRAM sin pintarlo (`LoadImage`, una orden 0xA0).
pub fn upload(x: i32, y: i32, w: i32, h: i32) {
    if let Some(d) = dll() {
        (d.upload)(x, y, w, h);
    }
}

/// Antes de `DrawOTag` y `DrawPrim`.
pub fn begin_draw() {
    if let Some(d) = dll() {
        (d.begin_draw)();
    }
}

/// Después de `DrawOTag` (`table`) o de `DrawPrim`. Con la tabla de ordenación acaba un fotograma del juego: los
/// vértices que el GTE proyecte a partir de ahora son ya del siguiente.
pub fn end_draw(table: bool) {
    if let Some(d) = dll() {
        (d.end_draw)();
    }
    if table {
        px_next_gen();
    }
}

/// Pinta la pantalla en la ventana (de `width`×`height`), con la proporción de la tele (4:3) y bandas negras.
pub fn present(sh: &Show, width: usize, height: usize) {
    if let Some(d) = dll() {
        unsafe { (d.present)(&sh.api(), width as u32, height as u32) };
    }
}

/// La pantalla a la resolución de la DLL, para las capturas (0RGB). `None` si no se puede (vídeo de 24 bits…).
pub fn capture(sh: &Show) -> Option<(Vec<u32>, usize, usize)> {
    let d = dll()?;
    let mut buf = vec![0u32; VRAM_W * VRAM_H * unsafe { SCALE * SCALE }];
    let (mut w, mut h) = (0u32, 0u32);
    let ok = unsafe { (d.capture)(&sh.api(), buf.as_mut_ptr(), buf.len(), &mut w, &mut h) };
    if ok == 0 {
        return None;
    }
    buf.truncate((w * h) as usize);
    Some((buf, w as usize, h as usize))
}

// ---------------------------------------------------------------------------------------------------------------
// Las filas cambiadas y la precisión de subpíxel.

/// Filas de la VRAM que la GPU por software ha cambiado desde la última subida (un bit por fila).
static mut DIRTY: [u64; VRAM_H / 64] = [0; VRAM_H / 64];

/// La GPU por software ha escrito en las filas `y0..=y1` (con la vuelta de la VRAM).
pub fn mark_rows(y0: i32, y1: i32) {
    let d = unsafe { &mut *addr_of_mut!(DIRTY) };
    if y1 - y0 >= VRAM_H as i32 - 1 {
        d.fill(!0);
        return;
    }
    for y in y0..=y1 {
        let y = (y as usize) & (VRAM_H - 1);
        d[y / 64] |= 1 << (y % 64);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Precisión de subpíxel: la tabla de los vértices que ha proyectado el GTE.

const PX_SIZE: usize = 1 << 16;
const PX_PROBE: usize = 16;
/// Candidatos que se miran por vértice.
const PX_CANDS: usize = 4;

#[derive(Clone, Copy)]
struct Px {
    key: u32,
    gen: u32,
    /// Orden en que el GTE lo proyectó (cuenta todas las proyecciones).
    seq: u32,
    x: f32,
    y: f32,
    /// Profundidad (Z en el espacio de la cámara).
    w: f32,
    /// La posición es la proyección de verdad, no la de la consola: el GTE recortó el vértice (fuera de ±1024) o la
    /// división se desbordó (muy cerca). El entero de la primitiva no se parece a (x, y).
    odd: bool,
    /// La distancia de proyección (H) con que se proyectó.
    h: f32,
    /// Lo 3D, para los fotogramas intermedios (interp.rs).
    v3: crate::interp::V3,
}

/// En el montón (solo con la DLL): un megabyte más en el ejecutable subiría la pila por encima de los 16 MB.
static mut PX: *mut [Px; PX_SIZE] = std::ptr::null_mut();
/// Generación de la tabla: cambia al acabar cada `DrawOTag`; valen las entradas de esta y de la anterior.
static mut PX_GEN: u32 = 2;
static mut PX_SEQ: u32 = 0;
static mut PX_ON: bool = false;
static mut PERSPECTIVE: bool = false;

fn px_hash(key: u32) -> usize {
    (key.wrapping_mul(0x9E37_79B1) >> 16) as usize & (PX_SIZE - 1)
}

/// El GTE ha proyectado un vértice en `key` (SXY: x en los 16 bits bajos, y en los altos), que de verdad cae en (x, y),
/// a la profundidad `w`; `odd` si (x, y) no es lo que dio el GTE (ver `Px::odd`).
///
/// Otro vértice con el mismo SXY y otra profundidad no borra este: los dos quedan de candidatos, y al dibujar se elige
/// (`polygon_pos`).
pub fn note_sxy(key: u32, x: f64, y: f64, w: f64, h: f32, odd: bool, v3: crate::interp::V3) {
    unsafe {
        if !PX_ON {
            return;
        }
        let t = &mut *PX;
        let gen = PX_GEN;
        PX_SEQ = PX_SEQ.wrapping_add(1);
        let w = w as f32;
        let new = Px { key, gen, seq: PX_SEQ, x: x as f32, y: y as f32, w, odd, h, v3 };
        let h = px_hash(key);
        let mut free = None;
        for i in 0..PX_PROBE {
            let s = (h + i) & (PX_SIZE - 1);
            let e = &t[s];
            if e.gen + 1 < gen {
                free.get_or_insert(s);
            } else if e.key == key && e.odd == odd && (e.w - w).abs() <= w.abs() * (1.0 / 64.0) {
                // El mismo vértice otra vez (o el del fotograma anterior, que no se ha movido).
                t[s] = new;
                return;
            }
        }
        t[free.unwrap_or(h)] = new;
    }
}

/// Las entradas de `key` que valen (de esta generación o de la anterior).
fn px_lookup(key: u32, out: &mut [Px; PX_CANDS]) -> usize {
    let mut n = 0;
    unsafe {
        if !PX_ON {
            return 0;
        }
        let t = &*PX;
        let gen = PX_GEN;
        let h = px_hash(key);
        for i in 0..PX_PROBE {
            let e = &t[(h + i) & (PX_SIZE - 1)];
            if e.key == key && e.gen + 1 >= gen && n < PX_CANDS {
                out[n] = *e;
                n += 1;
            }
        }
    }
    n
}

fn px_next_gen() {
    unsafe { PX_GEN += 1 };
    persp_report();
}

/// De dónde sale la posición de un vértice (para `MOH_PERSP_STATS`).
#[derive(Clone, Copy, PartialEq, Eq, Default)]
pub enum Src {
    /// La del GTE, con su profundidad.
    #[default]
    Exact,
    /// Había varios vértices con el mismo entero; elegido el que se proyectó junto a los demás del polígono.
    Picked,
    /// La proyección de verdad de un vértice que el GTE recortó o no supo dividir.
    Odd,
    /// No está en la tabla (no salió del GTE, o se perdió).
    Missing,
    /// Está, pero no se parece al entero de la primitiva o su profundidad no es positiva.
    Mismatch,
    /// Había varios candidatos y no está claro cuál es.
    Unsure,
}

/// La posición de un vértice de polígono en la tarjeta: la exacta si el GTE la apuntó, si no la entera; y su
/// profundidad, NaN si no se sabe (ese polígono va en línea recta, con todos sus vértices donde los pone la consola).
#[derive(Clone, Copy, Default)]
pub struct VPos {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub src: Src,
    /// Lo 3D del vértice (interp.rs), si se sabe.
    pub v3: crate::interp::V3,
    /// Posición en el espacio de la cámara (en las unidades de `w`) y con qué se proyectó: H y centro (OFX, OFY); H = 0
    /// si no se sabe. Para recortar contra el plano cercano lo que pasa muy cerca o detrás de la cámara (gpu.rs).
    pub cam: [f32; 3],
    pub proj: [f32; 3],
}

// ---------------------------------------------------------------------------------------------------------------
// Posiciones exactas de los triángulos que añade el recorte cercano (comp.rs): sus vértices nuevos caen a menudo fuera
// de ±1024, el GTE los deja en el borde y varios comparten SXY, así que la tabla no sabe cuál es cuál.

#[derive(Default)]
struct Exact {
    cur: std::collections::HashMap<usize, ([u32; 3], [VPos; 3])>,
    prev: std::collections::HashMap<usize, ([u32; 3], [VPos; 3])>,
    /// La última proyección del GTE (`note_last`).
    last: VPos,
    /// Las tres últimas, de la más antigua a la última (None: un SXY escrito a mano, no una proyección): las de un RTPT.
    last3: [Option<VPos>; 3],
    /// Palabras de posición que el C guardó desde el GTE (`port_gte_stsxy`): dirección -> (palabra, posición exacta).
    vcur: std::collections::HashMap<usize, (u32, VPos)>,
    vprev: std::collections::HashMap<usize, (u32, VPos)>,
}

static mut EXACT: Option<Exact> = None;

fn exact_st() -> &'static mut Exact {
    unsafe { (*std::ptr::addr_of_mut!(EXACT)).get_or_insert_with(Default::default) }
}

/// El GTE acaba de proyectar un vértice: dónde cae de verdad (sin recortar), su profundidad y lo 3D.
/// `w` <= 0: detrás de la cámara (x e y no valen; `cam` y `proj`, sí).
pub fn note_last(x: f32, y: f32, w: f32, v3: crate::interp::V3, cam: [f32; 3], proj: [f32; 3]) {
    if !active() {
        return;
    }
    let s = exact_st();
    s.last = VPos { x, y, w, src: Src::Odd, v3, cam, proj };
    s.last3 = [s.last3[1], s.last3[2], Some(s.last)];
}

/// Alguien escribió un registro SXY del GTE a mano (MTC2 12-15): esa entrada ya no es una proyección.
pub fn note_sxy_write(reg: u32) {
    if !active() {
        return;
    }
    let s = exact_st();
    match reg {
        12..=14 => s.last3[reg as usize - 12] = None,
        _ => s.last3 = [s.last3[1], s.last3[2], None],
    }
}

/// El C guardó el registro SXY `reg` (12-14) del GTE, que vale `word`, en `addr`.
pub fn note_store(addr: usize, reg: u32, word: u32) {
    if !active() {
        return;
    }
    let s = exact_st();
    match s.last3.get(reg.wrapping_sub(12) as usize).copied().flatten() {
        Some(p) => {
            s.vcur.insert(addr, (word, p));
        }
        None => {
            s.vcur.remove(&addr);
        }
    }
}

/// La palabra de posición de `src` se copió a `dst`.
pub fn note_moved(dst: usize, src: usize) {
    if !active() {
        return;
    }
    let s = exact_st();
    match s.vcur.get(&src).copied() {
        Some(e) => {
            s.vcur.insert(dst, e);
        }
        None => {
            s.vcur.remove(&dst);
        }
    }
}

/// La posición exacta del vértice cuya palabra de posición está en `addr`, si el C la guardó desde el GTE y no ha
/// cambiado.
pub fn vert_exact(addr: usize, word: u32) -> Option<VPos> {
    let s = exact_st();
    let &(w, p) = s.vcur.get(&addr).or_else(|| s.vprev.get(&addr))?;
    // La GPU mira 11 bits de cada coordenada.
    // Detrás de la cámara (w <= 0) también vale: gpu.rs lo recorta con su posición en el espacio de la cámara.
    (w & 0x07FF_07FF == word & 0x07FF_07FF && (p.w > 0.0 || p.proj[0] > 0.0)).then_some(p)
}

/// La última proyección del GTE (`w` <= 0: detrás de la cámara).
pub fn last_one() -> Option<VPos> {
    exact_st().last3[2]
}

/// Las tres últimas proyecciones del GTE (las de un RTPT, en orden; `w` <= 0: detrás de la cámara).
pub fn last3_exact() -> Option<[VPos; 3]> {
    let l = exact_st().last3;
    Some([l[0]?, l[1]?, l[2]?])
}

/// La última proyección del GTE (`note_last`).
pub fn last_exact() -> VPos {
    exact_st().last
}

/// El triángulo cuyas palabras de orden empiezan en `addr` (con estas palabras de posición) cae en `pos`.
pub fn note_exact(addr: usize, sxy: [u32; 3], pos: [VPos; 3]) {
    if !active() {
        return;
    }
    exact_st().cur.insert(addr, (sxy, pos));
}

/// Las posiciones exactas de la orden en `addr`, si comp.rs las dio y las palabras de posición son las mismas.
pub fn exact(addr: usize, words: &[u32]) -> Option<[VPos; 3]> {
    if addr == 0 {
        return None;
    }
    let s = exact_st();
    let (sxy, pos) = s.cur.get(&addr).or_else(|| s.prev.get(&addr))?;
    (0..3).all(|i| sxy[i] == words[i]).then_some(*pos)
}

/// Primitivas 2D en píxeles fijos (desde, hasta): sus vértices no se buscan en la tabla del GTE.
static PLAIN: std::sync::Mutex<(usize, usize)> = std::sync::Mutex::new((0, 0));

/// sky.c: las primitivas de `p` (`bytes` bytes) son 2D en píxeles fijos (las bandas del degradado del cielo).
#[no_mangle]
pub extern "C" fn port_gfx_plain(p: *const u8, bytes: u32) {
    *PLAIN.lock().unwrap() = (p as usize, p as usize + bytes as usize);
}

static GTE_HUD: std::sync::Mutex<(usize, usize)> = std::sync::Mutex::new((0, 0));

/// Para el C: las primitivas de `p` son del HUD (que la tarjeta estrecha en panorámico) pero con la X proyectada por el
/// GTE, que ya la estrecha (la aguja de la brújula, hit_indicator.c).
#[no_mangle]
pub extern "C" fn port_gfx_gte_hud(p: *const u8, bytes: u32) {
    *GTE_HUD.lock().unwrap() = (p as usize, p as usize + bytes as usize);
}

/// ¿Está la orden en `addr` entre las del HUD proyectadas por el GTE?
pub fn gte_hud(addr: usize) -> bool {
    let (a, b) = *GTE_HUD.lock().unwrap();
    addr >= a && addr < b
}

/// ¿Está la orden en `addr` entre las primitivas 2D en píxeles fijos?
pub fn plain(addr: usize) -> bool {
    let (a, b) = *PLAIN.lock().unwrap();
    addr >= a && addr < b
}

/// Acaba un dibujo (DrawOTag).
pub fn exact_rotate() {
    let s = exact_st();
    if !s.cur.is_empty() || !s.prev.is_empty() {
        std::mem::swap(&mut s.cur, &mut s.prev);
        s.cur.clear();
    }
    if !s.vcur.is_empty() || !s.vprev.is_empty() {
        std::mem::swap(&mut s.vcur, &mut s.vprev);
        s.vcur.clear();
    }
}

/// Las posiciones de los vértices de un polígono, por sus palabras de posición (SXY, la GPU mira 11 bits).
///
/// Cuando un SXY tiene varios candidatos (vértices distintos que cayeron en el mismo píxel), se eligen los que el GTE
/// proyectó más juntos: los de un polígono salen de la misma RTPT o de proyecciones seguidas. A igualdad, los de
/// profundidades más parecidas.
/// Los cuadriláteros con vértices que no salieron del GTE (los sprites de humo, fogonazos y chispas: Sprite_Draw los
/// monta alrededor de un punto proyectado, con esquinas reflejadas) quedaban en píxeles enteros de la consola y daban
/// saltitos mientras el mundo se mueve suave. Los vértices que faltan se mueven lo mismo que, de media, se mueven de su
/// entero los que sí están (o, si no está ninguno, lo que se mueve el centro). Menos de un píxel de la consola.
/// Devuelve la profundidad del punto central cuando ninguna esquina está en la tabla y el centro sí (un sprite montado
/// alrededor de un punto proyectado), y la H con que se proyectó: con ellas, gpu.rs le da profundidad al sprite entero.
pub fn sprite_subpixel(words: &[u32], out: &mut [VPos]) -> Option<(f32, f32)> {
    let sx = |v: u32| (((v << 21) as i32) >> 21) as f32;
    if out.len() != 4 || !out.iter().any(|p| p.src == Src::Missing) {
        return None;
    }
    let mut center = None;
    let mut d = (0.0f32, 0.0f32, 0u32);
    for (p, &w) in out.iter().zip(words) {
        if p.src != Src::Missing && p.src != Src::Mismatch {
            d.0 += p.x - sx(w & 0xFFFF);
            d.1 += p.y - sx(w >> 16);
            d.2 += 1;
        }
    }
    let (dx, dy) = if d.2 > 0 {
        (d.0 / d.2 as f32, d.1 / d.2 as f32)
    } else {
        let (cx, cy) = words.iter().fold((0i32, 0i32), |a, &w| (a.0 + sx(w & 0xFFFF) as i32, a.1 + sx(w >> 16) as i32));
        if cx % 4 != 0 || cy % 4 != 0 {
            return None;
        }
        let key = ((cx / 4) as u32 & 0xFFFF) | (((cy / 4) as u32) << 16);
        let mut c = [Px { key: 0, gen: 0, seq: 0, x: 0.0, y: 0.0, w: 0.0, odd: false, h: 0.0, v3: Default::default() }; PX_CANDS];
        let n = px_lookup(key, &mut c);
        let e = c[..n].iter().filter(|e| !e.odd).max_by_key(|e| e.seq)?;
        center = (e.w > 0.0 && e.h > 0.0).then_some((e.w, e.h));
        (e.x - (cx / 4) as f32, e.y - (cy / 4) as f32)
    };
    if dx.abs() >= 1.0 || dy.abs() >= 1.0 {
        return None;
    }
    for p in out.iter_mut().filter(|p| p.src == Src::Missing) {
        p.x += dx;
        p.y += dy;
    }
    center
}

/// Un cuadrilátero montado en 2D alrededor de un punto (un sprite): alguna esquina no salió del GTE y las cuatro forman
/// un paralelogramo exacto (esquinas reflejadas, o una caja alineada).
pub fn is_sprite(words: &[u32; 4], pos: &[VPos; 4]) -> bool {
    let p = words.map(|w| ((((w << 21) as i32) >> 21), (((w >> 16) << 21) as i32) >> 21));
    pos.iter().any(|p| matches!(p.src, Src::Missing | Src::Mismatch)) && p[0].0 + p[3].0 == p[1].0 + p[2].0 && p[0].1 + p[3].1 == p[1].1 + p[2].1
}

/// El punto proyectado del centro de un sprite (`is_sprite`), si salió del GTE en este dibujo y es del escenario o de
/// un objeto.
pub fn sprite_center(words: &[u32; 4]) -> Option<VPos> {
    let sx = |v: u32| ((v << 21) as i32) >> 21;
    let (cx, cy) = words.iter().fold((0, 0), |a, &w| (a.0 + sx(w & 0xFFFF), a.1 + sx(w >> 16)));
    if cx % 4 != 0 || cy % 4 != 0 {
        return None;
    }
    let key = ((cx / 4) as u32 & 0xFFFF) | (((cy / 4) as u32) << 16);
    let mut c = [Px { key: 0, gen: 0, seq: 0, x: 0.0, y: 0.0, w: 0.0, odd: false, h: 0.0, v3: Default::default() }; PX_CANDS];
    let n = px_lookup(key, &mut c);
    let e = c[..n].iter().filter(|e| !e.odd && e.w > 0.0).max_by_key(|e| e.seq)?;
    let ok = crate::interp::current(&e.v3) && matches!(e.v3.kind, crate::interp::WORLD | crate::interp::OBJ);
    ok.then(|| VPos { x: e.x, y: e.y, w: e.w, src: Src::Exact, v3: e.v3, ..Default::default() })
}

/// MOH_PERSP_STATS=1: lo que se pinta en el escenario (entradas 2-0x1FD), según cómo va con el búfer de profundidad:
/// polígonos con la profundidad de sus vértices, sprites con la de su centro, polígonos sin ella, líneas con ella y sin.
pub fn depth_stat(k: usize) {
    unsafe {
        if (*addr_of_mut!(STATS)).is_some() {
            (*addr_of_mut!(ZSTATS))[k] += 1;
        }
    }
}

static mut ZSTATS: [u64; 5] = [0; 5];

pub fn polygon_pos(words: &[u32], out: &mut [VPos]) {
    let sx = |v: u32| (((v << 21) as i32) >> 21) as f32;
    let persp = unsafe { PERSPECTIVE };
    let n = words.len();
    let mut cands = [[Px { key: 0, gen: 0, seq: 0, x: 0.0, y: 0.0, w: 0.0, odd: false, h: 0.0, v3: crate::interp::V3::default() }; PX_CANDS]; 4];
    let mut nc = [0usize; 4];
    let mut any_multi = false;
    for i in 0..n {
        let int = (sx(words[i] & 0xFFFF), sx(words[i] >> 16));
        out[i] = VPos { x: int.0, y: int.1, w: f32::NAN, src: Src::Missing, ..Default::default() };
        let mut all = [cands[i][0]; PX_CANDS];
        let found = px_lookup(words[i], &mut all);
        if found == 0 {
            continue;
        }
        out[i].src = Src::Mismatch;
        // La tabla guarda lo que salió del GTE (16 bits con signo); la GPU solo mira 11: si no coinciden, no vale.
        for c in &all[..found] {
            let near = (c.x - int.0).abs() < 1.0 && (c.y - int.1).abs() < 1.0;
            if c.w > 0.0 && (c.odd || near) {
                cands[i][nc[i]] = *c;
                nc[i] += 1;
            }
        }
        any_multi |= nc[i] > 1;
    }
    // La combinación de candidatos (uno por vértice).
    let mut pick = [0usize; 4];
    let mut unsure = false;
    if any_multi {
        let mut best = (u32::MAX, f32::MAX);
        let mut second = u32::MAX;
        let total: usize = (0..n).map(|i| nc[i].max(1)).product();
        for combo in 0..total {
            let mut c = combo;
            let mut idx = [0usize; 4];
            let (mut s0, mut s1, mut w0, mut w1) = (u32::MAX, 0u32, f32::MAX, 0f32);
            for i in 0..n {
                let k = nc[i].max(1);
                idx[i] = c % k;
                c /= k;
                if nc[i] > 0 {
                    let e = &cands[i][idx[i]];
                    s0 = s0.min(e.seq);
                    s1 = s1.max(e.seq);
                    w0 = w0.min(e.w);
                    w1 = w1.max(e.w);
                }
            }
            let score = (s1.wrapping_sub(s0), w1 / w0);
            if score.0 < best.0 || (score.0 == best.0 && score.1 < best.1) {
                second = second.min(best.0);
                best = score;
                pick = idx;
            } else {
                second = second.min(score.0);
            }
        }
        // Si otra combinación está casi igual de junta, no se sabe: si los candidatos tienen profundidades parecidas da
        // igual, si no, en línea recta, como antes.
        if second < best.0.saturating_mul(2) {
            let risky = (0..n).any(|i| {
                let ws = cands[i][..nc[i]].iter().map(|e| e.w);
                let (lo, hi) = ws.fold((f32::MAX, 0f32), |(lo, hi), w| (lo.min(w), hi.max(w)));
                nc[i] > 1 && hi > lo * 1.1
            });
            unsure = risky;
        }
    }
    // La posición sale solo del SXY (el último candidato que apuntó el GTE), nunca del polígono: así un vértice cae en el
    // mismo sitio en todos los polígonos que lo comparten y entre ellos no quedan grietas. Lo que se elige por polígono
    // es solo la profundidad. Sin corrección de perspectiva, los vértices recortados van donde los pone la consola.
    let mut known = !unsure && persp;
    for i in 0..n {
        if nc[i] == 0 {
            known = false;
            continue;
        }
        let last = cands[i][..nc[i]].iter().max_by_key(|e| e.seq).unwrap();
        let e = &cands[i][pick[i]];
        let (x, y) = if last.odd && !persp { (sx(words[i] & 0xFFFF), sx(words[i] >> 16)) } else { (last.x, last.y) };
        out[i] = VPos {
            x,
            y,
            w: e.w,
            // Lo 3D, del mismo candidato que la posición (si no, dos polígonos que comparten el vértice lo moverían a
            // sitios distintos en los fotogramas intermedios: grietas), salvo que el último sea otro vértice a otra
            // profundidad que cae en el mismo píxel (el escenario lejano detrás de una barandilla): entonces, el elegido.
            v3: if crate::interp::current(&last.v3) && (nc[i] == 1 || (last.w - e.w).abs() <= e.w * (1.0 / 32.0)) {
                last.v3
            } else if !unsure && crate::interp::current(&e.v3) {
                e.v3
            } else {
                Default::default()
            },
            src: if e.odd {
                Src::Odd
            } else if nc[i] > 1 {
                if unsure { Src::Unsure } else { Src::Picked }
            } else {
                Src::Exact
            },
            ..Default::default()
        };
    }
    if !known {
        for v in out[..n].iter_mut() {
            v.w = f32::NAN;
        }
    }
    crack_check(words, out);
}

// MOH_PERSP_STATS: cada SXY tiene que caer en el mismo sitio en todos los polígonos que lo usan; si no, entre dos
// polígonos vecinos queda una grieta (una raya del fondo) o un escalón en la textura.
/// Generación, posición de cada SXY en ella, vértices en otro sitio y vértices mirados.
type Cracks = (u32, std::collections::HashMap<u32, (f32, f32)>, u64, u64);
static mut CRACK: Option<Cracks> = None;

fn crack_check(words: &[u32], out: &[VPos]) {
    unsafe {
        if (*addr_of_mut!(STATS)).is_none() {
            return;
        }
        let c = (*addr_of_mut!(CRACK)).get_or_insert_with(|| (0, Default::default(), 0, 0));
        if c.0 != PX_GEN {
            c.0 = PX_GEN;
            c.1.clear();
        }
        for (w, v) in words.iter().zip(out) {
            c.3 += 1;
            let p = *c.1.entry(*w).or_insert((v.x, v.y));
            if (p.0 - v.x).abs() > 1e-3 || (p.1 - v.y).abs() > 1e-3 {
                c.2 += 1;
            }
        }
    }
}

// MOH_PERSP_STATS=1: cuántos polígonos con textura van con corrección de perspectiva, y por qué no los demás.
static mut STATS: Option<[u64; 12]> = None;

/// Un polígono con textura: `src` de sus vértices (el peor manda) y su área en píxeles de la consola.
pub fn persp_stat(vs: &[VPos], area: f32) {
    unsafe {
        let Some(st) = (*addr_of_mut!(STATS)).as_mut() else { return };
        let worst = [Src::Missing, Src::Unsure, Src::Picked, Src::Odd]
            .into_iter()
            .position(|k| vs.iter().any(|v| v.src == k || (k == Src::Missing && v.src == Src::Mismatch)))
            .map_or(0, |i| i + 1);
        st[worst] += 1;
        if area >= 256.0 {
            st[5 + worst] += 1;
        }
        st[10] += vs.iter().filter(|v| v.src == Src::Odd).count() as u64;
        st[11] += vs.iter().filter(|v| v.src == Src::Picked).count() as u64;
    }
}

fn persp_report() {
    unsafe {
        let Some(st) = (*addr_of_mut!(STATS)).as_mut() else { return };
        if PX_GEN.is_multiple_of(300) {
            let total: u64 = st[..5].iter().sum();
            crate::log!(
                "persp: {total} polígonos con textura: exactos {}, falta un vértice {}, dudosos {}, elegidos entre \
                 varios {} ({} vértices), recortados {} ({} vértices); de 256 píxeles o más: {} {} {} {} {}",
                st[0], st[1], st[2], st[3], st[11], st[4], st[10], st[5], st[6], st[7], st[8], st[9]
            );
            *st = [0; 12];
            let z = &mut *addr_of_mut!(ZSTATS);
            crate::log!(
                "persp: en el escenario, con profundidad {}, sprites con la de su centro {}, sin profundidad {}; \
                 líneas con {} y sin {}",
                z[0], z[1], z[2], z[3], z[4]
            );
            *z = [0; 5];
            if let Some(c) = (*addr_of_mut!(CRACK)).as_mut() {
                crate::log!("persp: {} de {} vértices caen en otro sitio que en otro polígono", c.2, c.3);
                (c.2, c.3) = (0, 0);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Panorámico (MOH_WIDE=1), solo en los niveles (LEVEL y LEVEL2P); la shell y los vídeos siguen en 4:3.
//
// Cambia lo que ve el juego, así que va en las grabaciones (replay.rs) y vale también con la ventana por software
// (que lo enseña estrecho): el GTE pone la X de lo que proyecta a 3/4 de la distancia al centro, la cámara ensancha
// su volumen de visión 4/3 (src/level/camera.c) y el recorte del juego deja pasar lo que ahora cabe a los lados. La
// ventana estira la imagen a 16:9, que devuelve a lo proyectado su proporción, y lo que se pinta en 2D (lo que cuelga
// de la entrada 0 de cada vista en la tabla de ordenación: marcador, textos, mira…) se estrecha en la DLL para que no
// se deforme; los rellenos de todo el ancho (fundidos, destellos) no, para que sigan cubriendo la pantalla.

static mut WIDE_ON: bool = false;
static mut DEPTH_ON: bool = false;

/// Hay nivel cargado y búfer de profundidad.
pub fn depth() -> bool {
    unsafe { DEPTH_ON }
}

/// El panorámico está puesto ahora (MOH_WIDE y un nivel cargado).
pub fn wide() -> bool {
    unsafe { WIDE_ON }
}

/// Se ha cargado el overlay `file`.
pub fn on_overlay(file: &str) {
    fullview_overlay(file);
    crate::extras::on_overlay(file);
    crate::fog::on_overlay(file == "LEVEL.BIN" || file == "LEVEL2P.BIN");
    crate::light::on_overlay(file == "LEVEL.BIN" || file == "LEVEL2P.BIN");
    crate::interp::on_overlay(file);
    crate::psx::gpu::on_overlay(file == "LEVEL.BIN" || file == "LEVEL2P.BIN");
    // Búfer de profundidad: solo en los niveles (en la shell las tablas son otras); MOH_DEPTH=0 lo quita.
    let depth = std::env::var("MOH_DEPTH").map_or(true, |v| v != "0");
    unsafe { DEPTH_ON = depth && (file == "LEVEL.BIN" || file == "LEVEL2P.BIN") };
    let cfg = std::env::var("MOH_WIDE").is_ok_and(|v| v != "0" && !v.is_empty());
    let on = cfg && (file == "LEVEL.BIN" || file == "LEVEL2P.BIN");
    unsafe {
        if on != WIDE_ON {
            crate::log!("panorámico: {}", if on { "sí" } else { "no" });
        }
        WIDE_ON = on;
    }
}

/// Para el C del juego (src/level/camera.c).
#[no_mangle]
pub extern "C" fn port_widescreen() -> i32 {
    wide() as i32
}

// ---------------------------------------------------------------------------------------------------------------
// Pantalla propia en la pantalla partida (MOH_FULLVIEW=1; en red, siempre salvo MOH_FULLVIEW=0).
//
// LEVEL2P dibuja las dos vistas a altura completa, sin doble búfer: la del jugador 1 en (0, 0) y la del 2 en (0, 240)
// (src/level2p/display.c). Dibujar cambia la partida (las poses de los modelos y lo que se ha visto se calculan al
// dibujar), así que en red los dos PCs dibujan las dos y cada uno enseña la de su jugador; en un solo PC, F3 cambia de
// vista. Lo ve el juego, así que va en las grabaciones (replay.rs).

static mut FULL_ON: bool = false;
static mut FULL_SHOWN: bool = false;
static mut FULL_VIEW: usize = 0;

fn fullview_overlay(file: &str) {
    let cfg = std::env::var("MOH_FULLVIEW").is_ok_and(|v| v != "0" && !v.is_empty());
    let on = cfg && file == "LEVEL2P.BIN";
    unsafe {
        if on != FULL_ON {
            crate::log!("pantalla propia: {}", if on { "sí" } else { "no" });
        }
        FULL_ON = on;
        FULL_SHOWN = false;
        // En un solo PC, la vista que se enseña al empezar: MOH_FULLVIEW_PLAYER=2, la del jugador 2.
        FULL_VIEW = std::env::var("MOH_FULLVIEW_PLAYER").is_ok_and(|v| v.trim() == "2") as usize;
    }
}

/// Para el C del juego: LEVEL2P dibuja cada vista a pantalla completa.
#[no_mangle]
pub extern "C" fn port_fullview() -> i32 {
    unsafe { FULL_ON as i32 }
}

/// El C de LEVEL2P ha puesto la pantalla a pantalla completa (InitDisplay): desde aquí se enseña una sola vista.
#[no_mangle]
pub extern "C" fn port_fullview_shown() {
    unsafe { FULL_SHOWN = FULL_ON }
}

/// Para el C del juego: el jugador cuya vista enseña este PC (0 o 1), o -1 si se enseñan las dos (pantalla partida).
/// Solo para lo que no cambia la partida, como el volumen de los sonidos (cada PC oye desde su jugador).
#[no_mangle]
pub extern "C" fn port_fullview_player() -> i32 {
    unsafe {
        if !FULL_ON {
            return -1;
        }
        (if crate::net::active() { crate::net::local_player() } else { FULL_VIEW }) as i32
    }
}

/// La fila de la VRAM desde la que se enseña la pantalla, si se enseña una sola vista: la del jugador de este PC.
pub fn fullview_y() -> Option<i32> {
    unsafe {
        if !FULL_SHOWN {
            return None;
        }
        let v = if crate::net::active() { crate::net::local_player() } else { FULL_VIEW };
        Some(240 * v as i32)
    }
}

/// En un solo PC, cambia la vista que se enseña (F3).
pub fn fullview_toggle() {
    unsafe {
        if FULL_SHOWN && !crate::net::active() {
            FULL_VIEW ^= 1;
            crate::log!("pantalla propia: vista del jugador {}", FULL_VIEW + 1);
        }
    }
}
