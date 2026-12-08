//! La luz de los fogonazos (MOH_FLASHLIGHT=0 la quita), solo para la GPU por tarjeta: en la consola el fogonazo de un
//! disparo era un sprite y nada más; aquí también ilumina lo que tiene cerca (paredes, suelo, soldados y el arma).
//!
//! `Flash_Draw` (particles.c) dice bajo `PORT` dónde está cada fogonazo que se dibuja, con la matriz de la cámara del
//! fotograma; aquí se pasa al espacio de la cámara, el mismo de las posiciones de los vértices que se apuntan para los
//! fotogramas intermedios (interp.rs, `V3::c`). Al pintar (psx/gpu.rs) cada polígono 3D lleva la luz más cercana en su
//! `Mode` y la tarjeta la calcula en cada píxel (gfx.wgsl). No toca nada del juego.

use std::ptr::addr_of_mut;

/// Fuerza de la luz (1: el doble de claro en su centro).
const STRENGTH: f32 = 0.9;

#[derive(Default)]
struct State {
    /// Los fogonazos del dibujo que se está montando (posición en el espacio de la cámara).
    cur: Vec<[f32; 3]>,
    on: bool,
}

static mut ST: Option<State> = None;

fn st() -> &'static mut State {
    unsafe { (*addr_of_mut!(ST)).get_or_insert_with(Default::default) }
}

/// Se carga un overlay: solo en los niveles, con la GPU por tarjeta.
pub fn on_overlay(level: bool) {
    let s = st();
    s.on = level && crate::gfx::active() && std::env::var("MOH_FLASHLIGHT").map_or(true, |v| v != "0");
    s.cur.clear();
}

/// La luz más cercana a los vértices dados (su posición en el espacio de la cámara), si alguna llega.
pub fn nearest(vs: &[crate::gfx::Vert]) -> Option<[f32; 4]> {
    let s = st();
    if !s.on || s.cur.is_empty() {
        return None;
    }
    let n = vs.len() as f32;
    let mid = [0, 1, 2].map(|i| vs.iter().map(|v| v.c[i]).sum::<f32>() / n);
    let d2 = |p: &[f32; 3]| (0..3).map(|i| (p[i] - mid[i]) * (p[i] - mid[i])).sum::<f32>();
    let best = s.cur.iter().min_by(|a, b| d2(a).total_cmp(&d2(b)))?;
    Some([best[0], best[1], best[2], STRENGTH])
}

/// Acaba un dibujo (DrawOTag).
pub fn rotate() {
    st().cur.clear();
}

/// Para particles.c: un fogonazo en `pos` (mundo) este fotograma, con la matriz de vista `cam` (la del GTE: rotación
/// en 4.12 y traslación).
#[no_mangle]
pub unsafe extern "C" fn port_flash_light(cam: *const crate::psx::libgte::Matrix, pos: *const i16) {
    let s = st();
    if !s.on || cam.is_null() || pos.is_null() || s.cur.len() >= 64 {
        return;
    }
    let m = &*cam;
    let v = [*pos, *pos.add(1), *pos.add(2)].map(|x| x as f64);
    let c = [0, 1, 2].map(|r| {
        ((m.m[r][0] as f64 * v[0] + m.m[r][1] as f64 * v[1] + m.m[r][2] as f64 * v[2]) / 4096.0 + m.t[r] as f64) as f32
    });
    s.cur.push(c);
}
