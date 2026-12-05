//! Registro: a la consola y a `moh.log`, junto al ejecutable (u otra ruta en `MOH_LOG`).

use std::io::Write;
use std::path::PathBuf;
use std::sync::Mutex;

static FILE: Mutex<Option<std::fs::File>> = Mutex::new(None);

fn path() -> PathBuf {
    if let Some(p) = std::env::var_os("MOH_LOG") {
        return PathBuf::from(p);
    }
    let exe = std::env::current_exe().unwrap_or_default();
    exe.parent().map(|d| d.join("moh.log")).unwrap_or_else(|| "moh.log".into())
}

/// El directorio del registro (ahí van también los volcados de replay.rs).
pub fn dir() -> PathBuf {
    path().parent().map(|d| d.to_path_buf()).unwrap_or_default()
}

pub fn init() {
    *FILE.lock().unwrap() = std::fs::File::create(path()).ok();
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
