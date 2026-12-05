//! Memoria y overlays.
//!
//! En la consola, `main` (src/main/main_text2.c) carga SHELL.BIN, LEVEL.BIN o LEVEL2P.BIN en la misma zona de RAM y
//! salta a su entrada. Aquí los tres ya están enlazados en el ejecutable, cada uno con sus símbolos renombrados
//! (`level__…`) y sus datos en su propia sección, entre `port_ov_<ov>_start` y `port_ov_<ov>_end` (build.rs). Cargar un
//! overlay es devolver esos datos a como venían en el disco, que es lo que hacía leer el archivo.

use crate::log;
use std::ptr::{addr_of, addr_of_mut};

/// Lo que en la consola era la RAM libre detrás del `.bss` del SLUS: el heap del juego (`InitHeap`). Va en el
/// ejecutable para que quede por debajo de 16 MB (include/gpu.h, addPrim). El original tenía 1 226 768 bytes; aquí
/// sobra sitio.
const RAM_SIZE: usize = 4 << 20;
#[repr(C, align(16))]
struct Ram([u8; RAM_SIZE]);
static mut PORT_RAM: Ram = Ram([0; RAM_SIZE]);

/// La RAM del juego (replay.rs la resume en la huella del estado).
pub fn ram() -> &'static [u8] {
    unsafe { &(*addr_of!(PORT_RAM)).0 }
}

/// El scratchpad (1 KB de RAM rápida en 0x1F800000): src/level/level.h, SCRATCHPAD().
#[no_mangle]
pub static mut g_PortScratchpad: [u8; 0x400] = [0; 0x400];

extern "C" {
    static mut g_CrtHeapAddr: *mut u8;
    static mut g_CrtHeapSize: u32;
    static mut port_ov_shell_start: u8;
    static mut port_ov_shell_end: u8;
    static mut port_ov_level_start: u8;
    static mut port_ov_level_end: u8;
    static mut port_ov_level2p_start: u8;
    static mut port_ov_level2p_end: u8;
}

struct Overlay {
    file: &'static str,
    start: *mut u8,
    end: *mut u8,
    /// Los datos tal como estaban al arrancar (los del disco).
    initial: Vec<u8>,
}

static mut OVERLAYS: Vec<Overlay> = Vec::new();

/// El overlay cargado ("SHELL.BIN", "LEVEL.BIN", "LEVEL2P.BIN"), o "" antes del primero.
pub static mut CURRENT: &str = "";

pub fn current() -> &'static str {
    unsafe { *addr_of!(CURRENT) }
}

pub fn init() {
    unsafe {
        // Lo que hacía el crt0 (`__start`): la base y el tamaño del heap.
        let ram = addr_of_mut!(PORT_RAM) as *mut u8;
        g_CrtHeapAddr = ram;
        g_CrtHeapSize = RAM_SIZE as u32;
        let table = [
            ("SHELL.BIN", addr_of_mut!(port_ov_shell_start), addr_of_mut!(port_ov_shell_end)),
            ("LEVEL.BIN", addr_of_mut!(port_ov_level_start), addr_of_mut!(port_ov_level_end)),
            ("LEVEL2P.BIN", addr_of_mut!(port_ov_level2p_start), addr_of_mut!(port_ov_level2p_end)),
        ];
        let ovs = &mut *addr_of_mut!(OVERLAYS);
        for (file, start, end) in table {
            let len = end as usize - start as usize;
            let initial = std::slice::from_raw_parts(start, len).to_vec();
            log!("overlay {file}: datos en {:p}..{:p} ({len} bytes)", start, end);
            ovs.push(Overlay { file, start, end, initial });
        }
        let top = ram as usize + RAM_SIZE;
        log!("RAM del juego en {:p}..{:#x}", ram, top);
        if top >= 1 << 24 {
            log!("AVISO: la RAM acaba por encima de 16 MB; la tabla de ordenación no podrá apuntar ahí");
        }
        let sp = &top as *const usize as usize;
        log!("pila en {sp:#x}");
        if sp >= 1 << 24 {
            log!("AVISO: la pila está por encima de 16 MB; las primitivas que el juego pone en ella no podrán ir en la tabla de ordenación");
        }
    }
}

/// `LoadOverlayFile` con PORT (src/main/main_text2.c): `name` es la ruta del CD (`\SHELL.BIN;1`…).
#[no_mangle]
pub unsafe extern "C" fn port_overlay_load(name: *const i8) -> i32 {
    let name = std::ffi::CStr::from_ptr(name).to_string_lossy();
    let ovs = &mut *addr_of_mut!(OVERLAYS);
    match ovs.iter().find(|o| name.to_ascii_uppercase().contains(o.file)) {
        Some(o) => {
            std::ptr::copy_nonoverlapping(o.initial.as_ptr(), o.start, o.initial.len());
            debug_assert_eq!(o.end as usize - o.start as usize, o.initial.len());
            CURRENT = o.file;
            crate::debug::on_overlay(o.file);
            crate::gfx::on_overlay(o.file);
            log!("overlay: {} cargado", o.file);
            0
        }
        None => {
            log!("overlay: no conozco {name}");
            -1
        }
    }
}
