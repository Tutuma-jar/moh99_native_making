//! Lo que en la consola hacían el hardware y el SDK de Sony (PSY-Q 4.6), con los mismos nombres y firmas en C.
//!
//! Lo que aún no está escrito lo genera build.rs como stub (`stubs`): devuelve 0 y lo dice la primera vez.

pub mod card;
pub mod cd;
pub mod gpu;
pub mod gte;
pub mod libgte;
pub mod log;
pub mod mdec;
pub mod pad;
pub mod spu;
pub mod stream;
pub mod sys;

#[allow(dead_code, static_mut_refs)]
pub mod stubs {
    include!(concat!(env!("OUT_DIR"), "/stubs.rs"));
}

use std::collections::HashMap;
use std::sync::Mutex;

static STUB_CALLS: Mutex<Option<HashMap<&'static str, u64>>> = Mutex::new(None);

/// Lo llaman los stubs generados: cuenta la llamada y avisa la primera vez.
pub fn stub_called(name: &'static str) {
    let mut g = STUB_CALLS.lock().unwrap();
    let n = g.get_or_insert_with(HashMap::new).entry(name).or_insert(0);
    *n += 1;
    if *n == 1 {
        crate::log!("stub: {name}");
    }
}

/// `ASSERT_FAIL()` / `FATAL_STOP()` del juego: en la consola, un `break` que paraba en el depurador.
#[no_mangle]
pub unsafe extern "C" fn port_assert_fail(file: *const i8, line: i32) {
    let file = std::ffi::CStr::from_ptr(file).to_string_lossy();
    crate::log!("ASSERT del juego en {file}:{line}");
    panic!("ASSERT del juego en {file}:{line}");
}

/// `addPrim` con una primitiva por encima de 16 MB (include/gpu.h).
#[no_mangle]
pub extern "C" fn port_bad_prim(p: *mut u8) {
    crate::log!("primitiva fuera de los 24 bits de la tabla de ordenación: {p:p}");
    panic!("primitiva fuera de los 24 bits: {p:p}");
}
