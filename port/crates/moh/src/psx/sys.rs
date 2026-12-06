//! libetc y libapi: el reloj del vídeo (VSync) y sus callbacks.
//!
//! En la consola, VSync(0) esperaba al siguiente retrazado vertical (60 Hz en NTSC). Aquí avanza el reloj del juego
//! un retrazado (clock.rs, que espera a que pase ese tiempo de verdad), presenta el fotograma, lee la entrada y llama
//! al callback que haya puesto el juego, que es lo que hacía la interrupción.

use std::sync::atomic::{AtomicU32, Ordering};

static TICKS: AtomicU32 = AtomicU32::new(0);

/// Retrazados que han pasado (el vigilante de crash.rs mira que avance).
pub fn vsync_count() -> u32 {
    TICKS.load(Ordering::Relaxed)
}
static mut VSYNC_CB: Option<extern "C" fn()> = None;
/// Veces que se ha mirado el contador (`VSync(-1)`) desde el último retrazado.
static mut POLLS: u32 = 0;
/// Las que hacen falta para que llegue el retrazado (ver `poll`).
const POLLS_PER_VSYNC: u32 = 5;

fn tick() {
    unsafe {
        POLLS = 0;
        let n = TICKS.load(Ordering::Relaxed);
        crate::replay::on_vsync(n);
        crate::net::on_vsync(n);
        crate::clock::advance(crate::clock::FRAME);
        let n = TICKS.fetch_add(1, Ordering::Relaxed) + 1;
        crate::debug::tick(n);
        crate::video::present();
        crate::psx::spu::pump();
        if let Some(cb) = VSYNC_CB {
            cb();
        }
    }
}

/// `VSync(-1)`: en la consola, el retrazado llegaba por su cuenta mientras el juego miraba el contador dando vueltas
/// (LEVEL lo hace en `Frame_Sync`, con trabajo de fondo entre vuelta y vuelta). Aquí llega a la quinta vez que se mira
/// sin que haya llegado: siempre la misma cantidad de trabajo de fondo y siempre dos retrazados por fotograma de LEVEL
/// (como una consola que nunca va justa), sin depender de lo rápido que vaya el PC. Una sola mirada suelta (la alarma
/// de prop.c) no lo hace llegar.
fn poll() {
    unsafe {
        POLLS += 1;
        if POLLS >= POLLS_PER_VSYNC {
            tick();
        }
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
