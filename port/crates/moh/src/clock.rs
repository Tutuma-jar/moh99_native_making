//! El reloj del juego.
//!
//! Todo lo que el juego puede notar del paso del tiempo (cuántos retrazados han pasado, cuándo salta la IRQ de la SPU,
//! cuándo llega un sector del CD o un fotograma de vídeo) se mide con este reloj, no con el de Windows. Avanza solo
//! cuando el juego lo hace avanzar (un retrazado, o una espera a un vídeo) y en pasos fijos, así que con la misma
//! entrada el juego hace siempre lo mismo, fotograma a fotograma: es lo que permite grabar una partida y repetirla
//! (replay.rs), y más adelante el multijugador en red.
//!
//! El tiempo real solo marca el paso: tras cada avance se espera a que el reloj de Windows llegue a la misma hora. Si
//! el juego va lento, el reloj del juego se queda atrás y la deuda se perdona (el juego va más lento en vez de saltarse
//! fotogramas, que es lo que haría depender del reloj real). `MOH_FAST=1` no espera nunca (para repetir grabaciones
//! deprisa).
//!
//! La unidad es la muestra de audio (1/44 100 s): un retrazado son 735 exactas, y un sector del CD 588 (o 294 a doble
//! velocidad).

use std::sync::OnceLock;
use std::time::{Duration, Instant};

/// Muestras por segundo: la unidad del reloj.
pub const RATE: u64 = crate::audio::RATE as u64;
/// Un retrazado (1/60 s).
pub const FRAME: u64 = RATE / 60;
/// Deuda con el tiempo real que se perdona de golpe (el juego no corre para recuperarla).
const MAX_DEBT: Duration = Duration::from_millis(100);

static mut NOW: u64 = 0;
static mut REAL0: Option<Instant> = None;

fn fast() -> bool {
    static F: OnceLock<bool> = OnceLock::new();
    *F.get_or_init(|| std::env::var_os("MOH_FAST").is_some())
}

/// MOH_FAST: no se espera al tiempo real.
pub fn is_fast() -> bool {
    fast()
}

/// Para los savestates (savestate.rs): vuelve a poner la hora del juego (sin esperar ni tocar el paso del tiempo real).
pub fn set_now(t: u64) {
    unsafe { NOW = t }
}

/// La hora del juego, en muestras desde el arranque.
pub fn now() -> u64 {
    unsafe { NOW }
}

/// Avanza el reloj `samples` muestras y espera a que el tiempo real llegue a esa hora.
pub fn advance(samples: u64) {
    unsafe {
        NOW += samples;
        if fast() || crate::psx::sys::resim() {
            return;
        }
        let real = Instant::now();
        let target_since = Duration::from_nanos(NOW * 1_000_000_000 / RATE);
        let real0 = *(*std::ptr::addr_of_mut!(REAL0)).get_or_insert(real);
        let target = real0 + target_since;
        if target > real {
            std::thread::sleep(target - real);
        } else if real - target > MAX_DEBT {
            REAL0 = Some(real - target_since);
        }
    }
}

/// Perdona un rato de tiempo real en que el juego ha estado parado a propósito (esperando al otro PC en red, net.rs):
/// el juego sigue desde ahí a su paso en vez de correr para recuperarlo, que lo volvería a poner por delante del otro.
pub fn forgive(d: Duration) {
    unsafe {
        if let Some(r) = (*std::ptr::addr_of_mut!(REAL0)).as_mut() {
            *r += d;
        }
    }
}

/// Muestras de un intervalo en tiempo real (para constantes como la latencia nominal del audio).
pub const fn samples(d: Duration) -> u64 {
    d.as_millis() as u64 * RATE / 1000
}

