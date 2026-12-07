//! Savestates en memoria (fase 7, paso 3): una copia de todo lo que forma la partida, para volver a ella (rollback).
//!
//! Se guardan las regiones de memoria del juego que compara replay.rs (los datos del SLUS y de cada overlay, la RAM
//! del juego, el scratchpad y la VRAM) y lo que el juego nota del motor: la SPU entera (con su RAM), el estado de la
//! GPU y del GTE, la hora del reloj, la cuenta de retrazados, el CD y el flujo de vídeo/XA, el ratón y la fase del
//! bucle por pasos (step.rs). La pila de C no hace falta: solo se guarda y se restaura entre dos pasos de
//! `Level2P_Step`, cuando no queda nada del juego en ella.
//!
//! No se guarda lo que no es del juego: lo que va a la tarjeta de sonido, la ventana, la grabación y la red. La copia
//! de la VRAM de la tarjeta gráfica se vuelve a subir entera al restaurar.

use crate::psx;

pub struct Savestate {
    /// Con la VRAM (el rollback no la guarda: el juego no la lee y al rehacer no se pinta).
    vram: bool,
    regions: Vec<(&'static str, Vec<u8>)>,
    spu: psx::spu::Snap,
    gpu: psx::gpu::Snap,
    gte: psx::gte::Gte,
    clock: u64,
    sys: (u32, u32),
    cd: psx::cd::Snap,
    stream: psx::stream::Snap,
    mouse: crate::mouse::Snap,
    step: [i32; 4],
}

/// Las regiones que guarda (la RAM de sonido va con la SPU).
fn regions(vram: bool) -> impl Iterator<Item = (&'static str, &'static [u8])> {
    crate::replay::regions().into_iter().filter(move |r| r.0 != "spu" && (vram || r.0 != "vram"))
}

pub fn save() -> Savestate {
    save_with(true)
}

/// Sin la VRAM, para el rollback.
pub fn save_lite() -> Savestate {
    save_with(false)
}

fn save_with(vram: bool) -> Savestate {
    Savestate {
        vram,
        regions: regions(vram).map(|(n, m)| (n, m.to_vec())).collect(),
        spu: psx::spu::save(),
        gpu: psx::gpu::save(),
        gte: psx::gte::save(),
        clock: crate::clock::now(),
        sys: psx::sys::save(),
        cd: psx::cd::save(),
        stream: psx::stream::save(),
        mouse: crate::mouse::save(),
        step: crate::step::save(),
    }
}

/// `MOH_SAVESTATE_SKIP=spu,clock…` (para depurar): lo que `load` no restaura, para ver qué hace falta.
fn skip(what: &str) -> bool {
    static S: std::sync::OnceLock<Vec<String>> = std::sync::OnceLock::new();
    S.get_or_init(|| std::env::var("MOH_SAVESTATE_SKIP").map(|v| v.split(',').map(|s| s.trim().into()).collect()).unwrap_or_default())
        .iter()
        .any(|s| s == what)
}

/// Como `save`, en un savestate que ya existe (con o sin VRAM, el que fuera): no pide memoria nueva.
pub fn save_into(s: &mut Savestate) {
    for ((name, mem), (sname, buf)) in regions(s.vram).zip(s.regions.iter_mut()) {
        debug_assert_eq!(name, *sname);
        buf.clear();
        buf.extend_from_slice(mem);
    }
    psx::spu::save_into(&mut s.spu);
    s.gpu = psx::gpu::save();
    s.gte = psx::gte::save();
    s.clock = crate::clock::now();
    s.sys = psx::sys::save();
    s.cd = psx::cd::save();
    s.stream = psx::stream::save();
    s.mouse = crate::mouse::save();
    s.step = crate::step::save();
}

/// Vuelve a `s`, reutilizando su memoria.
pub fn load(s: &Savestate) {
    for ((name, mem), (sname, saved)) in regions(s.vram).zip(&s.regions) {
        assert_eq!(name, *sname);
        assert_eq!(mem.len(), saved.len());
        if skip(name) {
            continue;
        }
        // Las regiones son memoria del juego (y la VRAM del motor) que solo se toca desde este hilo.
        unsafe { std::ptr::copy_nonoverlapping(saved.as_ptr(), mem.as_ptr() as *mut u8, saved.len()) };
    }
    if !skip("spu") {
        psx::spu::load(&s.spu);
    }
    if !skip("gpu") {
        psx::gpu::load(&s.gpu);
    }
    if !skip("gte") {
        psx::gte::load(&s.gte);
    }
    if !skip("clock") {
        crate::clock::set_now(s.clock);
    }
    psx::sys::load(s.sys);
    psx::cd::load(&s.cd);
    psx::stream::load(&s.stream);
    crate::mouse::load(&s.mouse);
    crate::step::load(s.step);
    if s.vram {
        crate::gfx::upload(0, 0, crate::video::VRAM_W as i32, crate::video::VRAM_H as i32);
    }
}

/// Bytes que ocupa (para el registro).
pub fn size(s: &Savestate) -> usize {
    s.regions.iter().map(|r| r.1.len()).sum::<usize>() + psx::spu::RAM_SIZE
}
