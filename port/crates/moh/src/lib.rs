//! Medal of Honor (PS1), nativo en Windows.
//!
//! El juego es el C decompilado de src/, enlazado en moh.exe (build.rs); este crate es el motor, moh_engine.dll, que
//! moh.exe carga al arrancar y al que le pasa el control (`moh_engine_main`). Rust pone lo que en la consola hacían el
//! hardware y el SDK de Sony (módulo `psx`), arranca el `main` original del SLUS y le sirve los overlays (módulo
//! `overlay`). Con el tiempo, cada subsistema del juego pasará también a Rust (port/replaced.txt).
#![allow(non_snake_case, non_upper_case_globals, clippy::missing_safety_doc)]

mod assets;
mod audio;
mod clock;
mod crash;
mod debug;
mod extras;
mod fog;
mod light;
mod game;
mod gamepad;
mod gfx;
mod graft;
mod interp;
mod link;
mod lan;
mod lobby;
mod menu;
mod mouse;
mod net;
mod overlay;
mod psx;
mod replay;
mod sfx;
mod savestate;
mod sony;
mod step;
mod video;

extern "C" {
    /// `main` del SLUS (src/main/main_text2.c), renombrado por build.rs: el planificador de overlays. No vuelve.
    fn psx_main();
}

/// La entrada del motor: la llama el `main` de moh.exe. No vuelve.
#[no_mangle]
pub extern "C" fn moh_engine_main() {
    psx::log::init();
    // Con el menú (menu.rs), la red y la grabación esperan a lo que se elija en él, con la ventana ya abierta.
    let menu = menu::wanted();
    if !menu {
        net::init();
        replay::init();
    }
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
    if menu {
        menu::run();
        replay::init();
    }
    net::wait_peer();
    net::start();
    unsafe { run_game() };
}

/// Por debajo de la base de la pila del hilo, dónde empieza la del juego (lo que usan el arranque de Windows y de
/// moh.exe y `moh_engine_main` cabe de sobra por encima).
const GAME_STACK_OFFSET: usize = 64 * 1024;

/// Arranca el juego con la pila siempre en la misma dirección. El C guarda a veces direcciones de la pila en su memoria
/// (`Zone_FloorAt` deja en `g_pFloorPos` el `VECTOR` de quien la llama), así que si la pila del juego empezara donde
/// acaban los marcos del motor, un cambio en Rust movería esas direcciones y cambiaría la huella de la memoria
/// (replay.rs): ni las grabaciones se podrían comparar con otro motor ni, en red, dos versiones del motor jugarían igual.
unsafe fn run_game() -> ! {
    let base: usize;
    let sp: usize;
    std::arch::asm!("mov {}, fs:[4]", out(reg) base);
    std::arch::asm!("mov {}, esp", out(reg) sp);
    let top = (base - GAME_STACK_OFFSET) & !0xF;
    if sp <= top + 0x100 {
        log!("pila: el motor ya usa más de {} KB; el juego empieza donde está", GAME_STACK_OFFSET / 1024);
        psx_main();
        unreachable!();
    }
    // Windows va dando la pila página a página (la de guarda): se tocan todas hasta la nueva cima, en orden.
    let mut a = sp & !0xFFF;
    while a > top - 0x1000 {
        a -= 0x1000;
        std::ptr::read_volatile(a as *const u8);
    }
    std::arch::asm!("mov esp, {top}", "call {f}", "ud2", top = in(reg) top, f = in(reg) psx_main as unsafe extern "C" fn() as usize, options(noreturn));
}
