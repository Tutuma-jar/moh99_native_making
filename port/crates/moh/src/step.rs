//! El motor lleva el bucle de la partida (fase 7, paso 1).
//!
//! En la consola, el juego esperaba los retrazados dentro de su propia pila (Frame_Sync mira `VSync(-1)` dando vueltas)
//! y aquí el retrazado llegaba dentro de esa llamada (psx/sys.rs). En LEVEL2P ahora es al revés: Level_Run le pasa al
//! motor una función de paso (src/level2p/port_step.h, `Level2P_Step`) que avanza el juego hasta el siguiente retrazado
//! y vuelve; el motor hace el retrazado (`sys::tick`) y la vuelve a llamar. Entre dos llamadas no queda nada del juego
//! en la pila: es lo que hace falta para el navegador (que exige devolver el control en cada fotograma) y para guardar
//! y restaurar el estado (rollback).
//!
//! Lo que no es un fotograma (cargar el nivel, una vida nueva, salir) sigue haciendo sus retrazados dentro, con
//! `VSync(0)`, como antes.

use crate::psx::sys;

/// Por debajo del marco de Level_Run, dónde empieza la pila de cada paso. El C guarda a veces direcciones de la pila
/// en su memoria (las huellas de replay.rs las ven), así que tienen que estar siempre en el mismo sitio, sin depender
/// de cuánto ocupen los marcos del motor que hay en medio (este módulo).
const STEP_STACK_GAP: usize = 64 * 1024;

/// El estado del bucle por pasos que el C guarda fuera de su memoria (para que sea la misma con los dos bucles):
/// [0] la fase de `Level2P_Step`, [1] la etapa de `Frame_SyncStep` y [2] su cuenta de retrazados. Lo que haga
/// savestates tiene que guardarlo.
static mut STATE: [i32; 4] = [0; 4];

/// Para los savestates (savestate.rs).
pub fn save() -> [i32; 4] {
    unsafe { STATE }
}

pub fn load(s: [i32; 4]) {
    unsafe { STATE = s }
}

#[no_mangle]
pub extern "C" fn port_step_state() -> *mut i32 {
    std::ptr::addr_of_mut!(STATE) as *mut i32
}

/// `MOH_STEP=0`: Level_Run hace su bucle de siempre, con los retrazados dentro de Frame_Sync. Sirve para comparar los
/// dos bucles con una grabación: tienen que dar las mismas huellas.
#[no_mangle]
pub extern "C" fn port_step_enabled() -> i32 {
    static ON: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    *ON.get_or_init(|| std::env::var("MOH_STEP").map_or(true, |v| v != "0")) as i32
}

/// `port_level_loop(step, frame)`: llama a `step` hasta que devuelve 0; cada vez que devuelve 1, un retrazado.
#[no_mangle]
pub unsafe extern "C" fn port_level_loop(step: extern "C" fn() -> i32, frame: usize) {
    let sp: usize;
    std::arch::asm!("mov {}, esp", out(reg) sp);
    let top = frame.wrapping_sub(STEP_STACK_GAP) & !0xF;
    if sp <= top + 0x1000 {
        crate::log!("paso: el motor ya usa más de {} KB bajo Level_Run; la pila del juego queda donde está", STEP_STACK_GAP / 1024);
        while step() != 0 {
            sys::tick();
        }
        return;
    }
    // Windows da la pila página a página: se tocan todas hasta la nueva cima, en orden (como run_game en lib.rs).
    let mut a = sp & !0xFFF;
    while a > top - 0x1000 {
        a -= 0x1000;
        std::ptr::read_volatile(a as *const u8);
    }
    crate::log!("paso: el motor lleva el bucle de LEVEL2P");
    let mut test = SaveTest::new();
    while call_on_stack(top, step) != 0 {
        if let Some(t) = test.as_mut() {
            t.between_steps();
        }
        sys::tick();
    }
    if let Some(t) = test {
        t.report();
    }
    crate::log!("paso: fin del nivel");
}

/// `MOH_SAVESTATE_TEST=periodo,fondo` (paso 3 de la fase 7): cada `periodo` retrazados guarda la partida, sigue `fondo`
/// retrazados, vuelve a donde guardó y los hace otra vez. Repitiendo una grabación, replay.rs compara las huellas de cada
/// retrazado las dos veces: si el savestate se dejara algo, saldrían distintas. Apunta en moh.log lo que tardan.
struct SaveTest {
    period: u32,
    depth: u32,
    saved: Option<(u32, crate::savestate::Savestate)>,
    /// El último retrazado al que se ha vuelto (para no volver otra vez).
    done: Option<u32>,
    saves: u32,
    loads: u32,
    save_time: std::time::Duration,
    load_time: std::time::Duration,
}

impl SaveTest {
    fn new() -> Option<SaveTest> {
        let v = std::env::var("MOH_SAVESTATE_TEST").ok()?;
        let (p, d) = v.split_once(',')?;
        let (period, depth) = (p.trim().parse().ok()?, d.trim().parse().ok()?);
        crate::log!("savestate: prueba cada {period} retrazados, volviendo {depth} atrás");
        Some(SaveTest {
            period,
            depth,
            saved: None,
            done: None,
            saves: 0,
            loads: 0,
            save_time: Default::default(),
            load_time: Default::default(),
        })
    }

    /// Entre dos pasos, antes del retrazado `n` (la cuenta actual).
    fn between_steps(&mut self) {
        let n = sys::vsync_count();
        if let Some((at, s)) = &self.saved {
            if n >= at + self.depth {
                let t = std::time::Instant::now();
                crate::savestate::load(s);
                self.load_time += t.elapsed();
                self.loads += 1;
                self.done = Some(*at);
                self.saved = None;
                if self.loads % 10 == 0 {
                    self.report();
                }
            }
            return;
        }
        if n > 0 && n % self.period == 0 && self.done != Some(n) {
            let t = std::time::Instant::now();
            let s = crate::savestate::save();
            self.save_time += t.elapsed();
            if self.saves == 0 {
                crate::log!("savestate: {} KB", crate::savestate::size(&s) / 1024);
            }
            self.saves += 1;
            self.saved = Some((n, s));
        }
    }

    fn report(&self) {
        let ms = |d: std::time::Duration, k: u32| d.as_secs_f64() * 1000.0 / k.max(1) as f64;
        crate::log!(
            "savestate: {} guardados ({:.2} ms de media), {} vueltas atrás ({:.2} ms de media)",
            self.saves,
            ms(self.save_time, self.saves),
            self.loads,
            ms(self.load_time, self.loads)
        );
    }
}

/// Llama a `f` con la pila en `top` y vuelve a la de antes.
unsafe fn call_on_stack(top: usize, f: extern "C" fn() -> i32) -> i32 {
    let r: i32;
    std::arch::asm!(
        "mov edi, esp",
        "mov esp, {top}",
        "call {f}",
        "mov esp, edi",
        top = in(reg) top,
        f = in(reg) f as usize,
        out("edi") _,
        lateout("eax") r,
        clobber_abi("C"),
    );
    r
}
