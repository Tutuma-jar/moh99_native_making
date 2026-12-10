//! Mejoras de imagen que no tenía la consola y que tocan lo que dibuja el juego (no solo cómo se pinta).
//!
//! - **Distancia de dibujo** (MOH_DRAWDIST, por defecto 4; 1, la de la consola). El escenario se veía hasta la
//!   distancia de visión de la escena (4500 si no dice otra) y, dentro, hasta donde llega la tabla de ordenación
//!   (profundidad 8192): más allá, de golpe, nada. Ahora el recorte del árbol de cada compartimento (tsp.c,
//!   `Compartment_CullTree`) mira `MOH_DRAWDIST` veces más lejos y lo que cae detrás del final de la tabla va a la
//!   entrada 0x1FD (comp.rs), después del cielo y con el búfer de profundidad, que lo ordena. La distancia que decide
//!   qué objetos existen o se ven (`Obj_InViewDist`, el plano lejano de la cámara) es la de siempre.
//!
//! - **Recorte cercano** (MOH_NEARCLIP=0 lo quita). La consola descartaba (o deformaba) los triángulos del escenario
//!   con un vértice detrás de la cámara o más cerca de lo que el GTE sabe dividir, y la GPU los que pasan de 1023×511
//!   píxeles: al pegarse a un muro, se abría. Ahora comp.rs los recorta en 3D contra un plano cercano y la GPU por
//!   tarjeta dibuja los grandes cuando sabe dónde caen de verdad sus vértices (psx/gpu.rs).
//!
//! - **Margen de vista** (MOH_VIEWMARGIN=1, lo pone el lanzador; solo en LEVEL). La mira inmediata (interp.rs) gira
//!   la imagen con lo que el ratón se ha movido y el juego aún no ha visto, y al lado de la pantalla salía lo que el
//!   juego no había dibujado: un hueco negro. Ahora el juego dibuja un poco más allá de los bordes: el volumen de visión
//!   de la cámara es más ancho en proporción (camera.c, también para qué objetos se ven), el árbol de los compartimentos
//!   (tsp.c) y el descarte de los triángulos fuera de la pantalla (comp.rs) miran `MARGIN` píxeles más allá, y el giro
//!   adelantado no pasa de lo que cubre ese margen (se frena suave al acercarse, sin pararse en seco: interp.rs).
//!
//! - **Cielo sin escalones** (MOH_SKYSMOOTH=0 lo quita). El degradado del cielo son 8 bandas fijas en pantalla y el
//!   horizonte saltaba de una a otra según la inclinación de la mirada; ahora se mueve de forma continua (sky.c).
//!
//! - **Pantalla de carga de 3 s** (MOH_LOADHOLD=0 lo quita). En el PC el nivel se carga en un momento y su arte
//!   apenas se veía: la misión espera, con la barra llena, a que hayan pasado `LOAD_HOLD` retrazados desde que se
//!   cargó el nivel (main_loop.c, `port_load_hold`).
//!
//! Cambia las primitivas que se escriben en la memoria del juego, así que viaja con las grabaciones y la partida en red
//! (replay.rs, `ENV`): los dos lados dibujan igual.

use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, Ordering};

/// Lo que dura como poco la pantalla de carga, en retrazados (3 s).
const LOAD_HOLD: u32 = 180;
/// El retrazado en que se cargó el nivel.
static LOAD_START: AtomicU32 = AtomicU32::new(0);

static NEAR_CLIP: AtomicBool = AtomicBool::new(false);
static SKY_SMOOTH: AtomicBool = AtomicBool::new(false);
static VIEW_MARGIN: AtomicBool = AtomicBool::new(false);

/// Píxeles que se dibujan más allá de cada lado de la pantalla con el margen de vista (x, y).
/// A lo ancho, casi lo que dejan las coordenadas de pantalla de la consola (11 bits): unos 28° de giro de más a cada lado
/// (con 128, solo 11°, y al girar rápido con el ratón se llegaba al tope en un tercio de los intermedios).
pub const MARGIN: (i32, i32) = (512, 120);

/// Veces la distancia de visión hasta la que se dibuja el escenario (1: como en la consola).
static DRAW_DIST: AtomicI32 = AtomicI32::new(1);

/// Se carga un overlay: se vuelven a leer los ajustes (en red llegan del anfitrión antes de empezar).
pub fn on_overlay(file: &str) {
    let level = file == "LEVEL.BIN" || file == "LEVEL2P.BIN";
    let d = std::env::var("MOH_DRAWDIST").ok().and_then(|v| v.trim().parse::<i32>().ok()).unwrap_or(4).clamp(1, 8);
    let d = if level { d } else { 1 };
    if level && DRAW_DIST.load(Ordering::Relaxed) != d {
        crate::log!("distancia de dibujo: ×{d}");
    }
    DRAW_DIST.store(d, Ordering::Relaxed);
    NEAR_CLIP.store(level && std::env::var("MOH_NEARCLIP").map_or(true, |v| v != "0"), Ordering::Relaxed);
    SKY_SMOOTH.store(level && std::env::var("MOH_SKYSMOOTH").map_or(true, |v| v != "0"), Ordering::Relaxed);
    let margin = file == "LEVEL.BIN" && std::env::var("MOH_VIEWMARGIN").is_ok_and(|v| v == "1");
    VIEW_MARGIN.store(margin, Ordering::Relaxed);
    if level {
        LOAD_START.store(crate::psx::sys::vsync_count(), Ordering::Relaxed);
    }
}

/// Para main_loop.c, con la barra de carga llena: los retrazados que faltan para que la pantalla de carga haya durado
/// `LOAD_HOLD`. Son retrazados de la partida, así que va en las grabaciones (MOH_LOADHOLD en `ENV`; las de antes de la
/// versión 7 no esperan) y en red los dos esperan igual.
#[no_mangle]
pub extern "C" fn port_load_hold() -> i32 {
    if !crate::replay::load_hold() || std::env::var("MOH_LOADHOLD").is_ok_and(|v| v == "0") {
        return 0;
    }
    let gone = crate::psx::sys::vsync_count().wrapping_sub(LOAD_START.load(Ordering::Relaxed));
    LOAD_HOLD.saturating_sub(gone) as i32
}

/// El margen de vista (x, y) en píxeles, o None si no está puesto.
pub fn view_margin() -> Option<(i32, i32)> {
    VIEW_MARGIN.load(Ordering::Relaxed).then_some(MARGIN)
}

/// Para camera.c y tsp.c: los píxeles de margen de vista en X (`axis` 0) o en Y (1); 0 sin él.
#[no_mangle]
pub extern "C" fn port_view_margin(axis: i32) -> i32 {
    view_margin().map_or(0, |m| if axis == 0 { m.0 } else { m.1 })
}

/// Recortar contra el plano cercano lo que la consola descartaba.
pub fn near_clip() -> bool {
    NEAR_CLIP.load(Ordering::Relaxed)
}

/// Más lejos que la consola.
pub fn far_draw() -> bool {
    DRAW_DIST.load(Ordering::Relaxed) > 1
}

/// Para tsp.c: el plano lejano (16.16) con el que se recortan los nodos de los compartimentos. La comparación del C es
/// con la profundidad << 16 en 32 bits con signo, así que no pasa de 32000.
#[no_mangle]
pub extern "C" fn port_world_far(far: i32) -> i32 {
    let d = DRAW_DIST.load(Ordering::Relaxed);
    if d <= 1 || far <= 0 {
        return far;
    }
    ((far as i64 * d as i64).min(32000 << 16)) as i32
}

/// Para sky.c: el horizonte del degradado del cielo sin escalones.
#[no_mangle]
pub extern "C" fn port_sky_smooth() -> i32 {
    SKY_SMOOTH.load(Ordering::Relaxed) as i32
}
