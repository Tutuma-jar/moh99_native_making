//! Injertos: las funciones del C reescritas en Rust ocupan el sitio de las de C.
//!
//! Las unidades de port/replaced.txt se siguen compilando en C (build.rs), como referencia, con 5 bytes de NOP al
//! principio de cada función. Al arrancar, en cada función de la tabla se escribe ahí un salto a su versión en Rust.
//! Así el C que la llama, y los punteros a ella que el juego guarda (`obj->onUpdate`…), siguen valiendo lo mismo, y la
//! memoria del juego queda igual se use la versión que se use: una grabación (replay.rs) hecha con una se puede
//! repetir con la otra y comparar retrazado a retrazado.
//!
//! `MOH_C=all` deja todas en C; `MOH_C=DelayedSound_Update,…` solo esas (con o sin el prefijo `level__`/`level2p__`),
//! para acotar cuál se comporta distinto.

use crate::game::{delayed_sound, level};
use crate::log;
use std::ffi::c_void;

#[link(name = "kernel32")]
extern "system" {
    fn VirtualProtect(addr: *mut c_void, size: usize, prot: u32, old: *mut u32) -> i32;
    fn FlushInstructionCache(process: isize, addr: *const c_void, size: usize) -> i32;
    fn GetCurrentProcess() -> isize;
}

const PAGE_EXECUTE_READWRITE: u32 = 0x40;
/// Lo que pone `-fpatchable-function-entry=5` (clang) al principio de cada función.
const NOPS: [u8; 5] = [0x66, 0x90, 0x66, 0x90, 0x90];

/// (nombre, dirección de la función C, dirección de la de Rust). La de Rust tiene que tener la misma firma: el
/// macro solo acepta las dos si se pueden convertir al mismo tipo de puntero a función.
macro_rules! graft {
    ($name:literal, $c:path, $rust:path) => {{
        let pair = [$c, $rust];
        ($name, pair[0] as usize, pair[1] as usize)
    }};
}

fn table() -> Vec<(&'static str, usize, usize)> {
    vec![
        graft!("level__DelayedSound_Update", level::l1::DelayedSound_Update, delayed_sound::update::<false>),
        graft!("level__DelayedSound_Create", level::l1::DelayedSound_Create, delayed_sound::create::<false>),
        graft!("level2p__DelayedSound_Update", level::l2::DelayedSound_Update, delayed_sound::update::<true>),
        graft!("level2p__DelayedSound_Create", level::l2::DelayedSound_Create, delayed_sound::create::<true>),
    ]
}

/// Si `MOH_C` pide la versión C de `name`.
fn keep_c(spec: &str, name: &str) -> bool {
    let bare = name.split_once("__").map_or(name, |p| p.1);
    spec.split(',').map(str::trim).any(|s| s.eq_ignore_ascii_case("all") || s == name || s == bare)
}

/// Pone los saltos. Antes de que corra nada del juego.
pub fn init() {
    let spec = std::env::var("MOH_C").unwrap_or_default();
    let (mut rust, mut c) = (Vec::new(), Vec::new());
    for (name, c_fn, rust_fn) in table() {
        if keep_c(&spec, name) {
            c.push(name);
            continue;
        }
        unsafe {
            let at = c_fn as *mut u8;
            if std::slice::from_raw_parts(at, 5) != NOPS {
                log!("injerto: {name} no empieza con el hueco para el salto (¿está su unidad en port/replaced.txt?); se queda la de C");
                c.push(name);
                continue;
            }
            let mut old = 0;
            VirtualProtect(at as *mut c_void, 5, PAGE_EXECUTE_READWRITE, &mut old);
            *at = 0xE9; // jmp rel32
            (at.add(1) as *mut i32).write_unaligned(rust_fn.wrapping_sub(c_fn + 5) as i32);
            VirtualProtect(at as *mut c_void, 5, old, &mut old);
            FlushInstructionCache(GetCurrentProcess(), at as *const c_void, 5);
        }
        rust.push(name);
    }
    log!("injertos: {} en Rust, {} en C {:?}", rust.len(), c.len(), c);
}
