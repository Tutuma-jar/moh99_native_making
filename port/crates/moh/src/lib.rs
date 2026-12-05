//! Medal of Honor (PS1), nativo en Windows.
//!
//! El juego es el C decompilado de src/, enlazado en moh.exe (build.rs); este crate es el motor, moh_engine.dll, que
//! moh.exe carga al arrancar y al que le pasa el control (`moh_engine_main`). Rust pone lo que en la consola hacían el
//! hardware y el SDK de Sony (módulo `psx`), arranca el `main` original del SLUS y le sirve los overlays (módulo
//! `overlay`). Con el tiempo, cada subsistema del juego pasará también a Rust (port/replaced.txt).
#![allow(non_snake_case, non_upper_case_globals, clippy::missing_safety_doc)]

mod audio;
mod clock;
mod crash;
mod debug;
mod game;
mod gamepad;
mod gfx;
mod graft;
mod mouse;
mod overlay;
mod psx;
mod replay;
mod sony;
mod video;

extern "C" {
    /// `main` del SLUS (src/main/main_text2.c), renombrado por build.rs: el planificador de overlays. No vuelve.
    fn psx_main();
}

/// La entrada del motor: la llama el `main` de moh.exe. No vuelve.
#[no_mangle]
pub extern "C" fn moh_engine_main() {
    psx::log::init();
    replay::init();
    crash::init();
    log!("moh: arranque ({} funciones del SDK aún son stubs)", psx::stubs::MISSING_FUNCS);
    if !psx::stubs::MISSING_DATA.is_empty() {
        log!("moh: datos que nadie define (a cero): {:?}", psx::stubs::MISSING_DATA);
    }
    overlay::init();
    graft::init();
    video::init();
    sony::init();
    audio::init();
    unsafe { psx_main() };
}
