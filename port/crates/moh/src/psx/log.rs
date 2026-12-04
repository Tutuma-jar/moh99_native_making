//! Registro: a la consola y a `moh.log`, junto al ejecutable.

use std::io::Write;
use std::sync::Mutex;

static FILE: Mutex<Option<std::fs::File>> = Mutex::new(None);

pub fn init() {
    let path = std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.join("moh.log")));
    if let Some(p) = path {
        *FILE.lock().unwrap() = std::fs::File::create(p).ok();
    }
}

pub fn write(line: &str) {
    eprintln!("{line}");
    if let Some(f) = FILE.lock().unwrap().as_mut() {
        let _ = writeln!(f, "{line}");
    }
}

#[macro_export]
macro_rules! log {
    ($($t:tt)*) => { $crate::psx::log::write(&format!($($t)*)) };
}

/// `printf` del juego (port/crates/moh/c/libc.c).
#[no_mangle]
pub unsafe extern "C" fn port_log_game(text: *const u8, len: i32) {
    let s = std::slice::from_raw_parts(text, len.max(0) as usize);
    let s = String::from_utf8_lossy(s);
    let s = s.trim_end_matches('\n');
    write(&format!("juego: {s}"));
}
