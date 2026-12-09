//! Niebla por píxel (MOH_FOG=0 la deja como en la consola), solo para la GPU por tarjeta.
//!
//! La consola pone la niebla en el color de cada vértice (el GTE mezcla el color hacia el del fondo según la
//! profundidad: DPCS en el escenario, comp.rs; DPCT en los modelos, render.c) y la GPU interpola ese color por el
//! triángulo. Así un polígono grande se nubla con su forma, y un soldado entero con una sola profundidad (la de su
//! último vértice proyectado): se nubla de golpe, en bloque. Aquí se apunta, aparte y sin tocar nada del juego, el color
//! sin niebla de cada vértice y la curva con la que se nubló; al pintar (psx/gpu.rs) el triángulo va con esos colores y
//! la tarjeta calcula la misma curva en cada píxel con su profundidad de verdad.
//!
//! Se busca por el SXY del vértice y el color que acabó en la primitiva: si no está (otra cosa con niebla, como las
//! partículas), se pinta como siempre.

use std::collections::HashMap;
use std::ptr::addr_of_mut;

/// La curva de la niebla: la fracción hacia el color del fondo a la profundidad z (en unidades de SZ) es
/// a + b / z + c · z, entre 0 y 1. Y el color del fondo, 0x00BBGGRR.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Curve {
    pub a: f32,
    pub b: f32,
    pub c: f32,
    pub color: u32,
}

#[derive(Default)]
struct State {
    /// (SXY, color con niebla) → (color sin niebla, curva). La de este dibujo y la del anterior.
    cur: HashMap<(u32, u32), (u32, Curve)>,
    prev: HashMap<(u32, u32), (u32, Curve)>,
    on: bool,
    /// Sin niebla (MOH_NOFOG=1): los vértices con niebla van con su color limpio y sin curva.
    none: bool,
}

static mut ST: Option<Box<State>> = None;

fn st() -> &'static mut State {
    unsafe { (*addr_of_mut!(ST)).get_or_insert_with(Default::default) }
}

/// Se carga un overlay: solo en los niveles, con la GPU por tarjeta y el búfer de profundidad.
pub fn on_overlay(level: bool) {
    let s = st();
    s.on = level && crate::gfx::active() && std::env::var("MOH_FOG").map_or(true, |v| v != "0");
    s.none = s.on && std::env::var("MOH_NOFOG").is_ok_and(|v| v != "0");
    s.cur.clear();
    s.prev.clear();
}

pub fn on() -> bool {
    st().on
}

/// Quitar la niebla en vez de pintarla por píxel.
pub fn none() -> bool {
    st().none
}

/// El vértice que cae en `sxy` se ha nublado de `inp` a `out` (0x00BBGGRR) con la curva `curve`.
pub fn note(sxy: u32, out: u32, inp: u32, curve: Curve) {
    let s = st();
    if s.on {
        s.cur.insert((sxy, out & 0xFF_FFFF), (inp & 0xFF_FFFF, curve));
    }
}

/// El color sin niebla y la curva del vértice en `sxy` que acabó con el color `out`.
pub fn lookup(sxy: u32, out: u32) -> Option<(u32, Curve)> {
    let s = st();
    let k = (sxy, out & 0xFF_FFFF);
    s.cur.get(&k).or_else(|| s.prev.get(&k)).copied()
}

/// Acaba un dibujo (DrawOTag): lo apuntado sirve todavía para el siguiente (LEVEL2P dibuja dos vistas).
pub fn rotate() {
    let s = st();
    if s.on {
        std::mem::swap(&mut s.cur, &mut s.prev);
        s.cur.clear();
    }
}
