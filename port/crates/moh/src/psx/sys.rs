//! libetc y libapi: el reloj del vídeo (VSync) y sus callbacks.
//!
//! En la consola, VSync(0) esperaba al siguiente retrazado vertical (60 Hz en NTSC). Aquí espera al siguiente tic de
//! 1/60 s, presenta el fotograma, lee la entrada y llama al callback que haya puesto el juego, que es lo que hacía la
//! interrupción.

use std::sync::atomic::{AtomicU32, Ordering};
use std::time::{Duration, Instant};

static TICKS: AtomicU32 = AtomicU32::new(0);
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
        TICKS.fetch_add(1, Ordering::Relaxed);
        crate::video::present();
        if let Some(cb) = VSYNC_CB {
            cb();
        }
    }
}

/// VSync(0): espera un retrazado. VSync(n > 1): espera n. VSync(-1): cuenta de retrazados. VSync(1): no espera.
#[no_mangle]
pub extern "C" fn VSync(mode: i32) -> i32 {
    match mode {
        m if m < 0 => TICKS.load(Ordering::Relaxed) as i32,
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
