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
//! - **Cielo sin escalones** (MOH_SKYSMOOTH=0 lo quita). El degradado del cielo son 8 bandas fijas en pantalla y el
//!   horizonte saltaba de una a otra según la inclinación de la mirada; ahora se mueve de forma continua (sky.c).
//!
//! Cambia las primitivas que se escriben en la memoria del juego, así que viaja con las grabaciones y la partida en red
//! (replay.rs, `ENV`): los dos lados dibujan igual.

use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};

static NEAR_CLIP: AtomicBool = AtomicBool::new(false);
static SKY_SMOOTH: AtomicBool = AtomicBool::new(false);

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
