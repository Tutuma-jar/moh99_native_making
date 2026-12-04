//! libetc y libapi: el reloj del vídeo (VSync) y sus callbacks.
//!
//! En la consola, VSync(0) esperaba al siguiente retrazado vertical (60 Hz en NTSC). Aquí espera al siguiente tic de
//! 1/60 s, presenta el fotograma, lee la entrada y llama al callback que haya puesto el juego, que es lo que hacía la
//! interrupción.

use std::sync::atomic::{AtomicU32, Ordering};
use std::time::{Duration, Instant};

static TICKS: AtomicU32 = AtomicU32::new(0);

/// Retrazados que han pasado (el vigilante de crash.rs mira que avance).
pub fn vsync_count() -> u32 {
    TICKS.load(Ordering::Relaxed)
}
static mut VSYNC_CB: Option<extern "C" fn()> = None;
static mut NEXT: Option<Instant> = None;

const FRAME: Duration = Duration::from_nanos(1_000_000_000 / 60);

fn tick() {
    unsafe {
        let now = Instant::now();
        let next = (*std::ptr::addr_of!(NEXT)).unwrap_or(now);
        if next > now {
            std::thread::sleep(next - now);
        }
        NEXT = Some((next + FRAME).max(Instant::now() - FRAME));
        let n = TICKS.fetch_add(1, Ordering::Relaxed) + 1;
        crate::debug::tick(n);
        crate::video::present();
        crate::psx::spu::pump();
        if let Some(cb) = VSYNC_CB {
            cb();
        }
    }
}

/// Sin esperar: si ya toca el retrazado, lo da (es lo que hacía la interrupción mientras el juego miraba el contador);
/// si no, cede la CPU un momento.
fn poll() {
    let due = unsafe { (*std::ptr::addr_of!(NEXT)).is_none_or(|n| Instant::now() >= n) };
    if due {
        tick();
    } else {
        std::thread::sleep(Duration::from_micros(500));
    }
}

/// VSync(0): espera un retrazado. VSync(n > 1): espera n. VSync(-1): cuenta de retrazados (LEVEL la mira en un bucle
/// hasta que cambia: aquí el retrazado llega dentro de la propia llamada). VSync(1): no espera.
#[no_mangle]
pub extern "C" fn VSync(mode: i32) -> i32 {
    match mode {
        m if m < 0 => {
            poll();
            TICKS.load(Ordering::Relaxed) as i32
        }
        0 => {
            tick();
            0
        }
        1 => 0,
        n => {
            for _ in 0..n {
                tick();
            }
            0
        }
    }
}

/// VSyncCallback(f): f se llama en cada retrazado (0 la quita).
#[no_mangle]
pub unsafe extern "C" fn VSyncCallback(f: Option<extern "C" fn()>) -> i32 {
    VSYNC_CB = f;
    0
}

// Interrupciones, secciones críticas y contadores: en el PC no hay interrupciones; lo que hacían (el retrazado, el
// CD, la GPU) se llama en su sitio (VSync, DsRead, DrawOTag).

#[no_mangle]
pub extern "C" fn ResetCallback() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn StopCallback() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn InterruptCallback(_irq: i32, _f: usize) -> usize {
    0
}

#[no_mangle]
pub extern "C" fn EnterCriticalSection() -> i32 {
    1
}

#[no_mangle]
pub extern "C" fn ExitCriticalSection() {}

#[no_mangle]
pub extern "C" fn DisableEvent(_ev: u32) -> i32 {
    1
}

#[no_mangle]
pub extern "C" fn StartRCnt(_spec: u32) -> i32 {
    1
}

#[no_mangle]
pub extern "C" fn StopRCnt(_spec: u32) -> i32 {
    1
}

/// SetSp(sp): el juego mueve la pila al scratchpad para las rutinas que más la usan (Obj_FloorHeight, colisiones) y la
/// devuelve después con el valor que esta le dio. En el PC la pila sigue donde está: no hace nada y devuelve 0, que
/// la segunda llamada también ignora.
#[no_mangle]
pub extern "C" fn SetSp(_sp: u32) -> u32 {
    0
}
