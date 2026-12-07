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
use std::sync::atomic::{AtomicBool, Ordering};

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
    let mut rb = crate::net::rollback_active().then(Rollback::default);
    while call_on_stack(top, step) != 0 {
        if let Some(t) = test.as_mut() {
            t.between_steps();
        }
        if let Some(r) = rb.as_mut() {
            if !r.between_steps(top, step) {
                break;
            }
        }
        BOUNDARY.store(true, Ordering::Relaxed);
        sys::tick();
        BOUNDARY.store(false, Ordering::Relaxed);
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

/// El retrazado que se va a hacer es entre dos pasos (y no dentro de uno, en una transición): solo ahí se puede
/// guardar la partida, y por eso solo ahí se juega con mandos predichos (net.rs).
static BOUNDARY: AtomicBool = AtomicBool::new(false);
/// Savestates de sobra que se guardan para reutilizar.
const MAX_SPARE: usize = 12;

pub fn at_boundary() -> bool {
    BOUNDARY.load(Ordering::Relaxed)
}

/// El rollback en red (net.rs): la partida guardada antes de cada retrazado par que usa mandos predichos, y la vuelta
/// atrás cuando llegan los de verdad y no coinciden.
#[derive(Default)]
struct Rollback {
    states: std::collections::VecDeque<(u32, crate::savestate::Savestate)>,
    /// Savestates ya usados, para no pedir memoria cada vez.
    spare: Vec<crate::savestate::Savestate>,
}

impl Rollback {
    fn save(&mut self, f: u32) {
        let s = match self.spare.pop() {
            Some(mut s) => {
                crate::savestate::save_into(&mut s);
                s
            }
            None => crate::savestate::save_lite(),
        };
        self.states.push_back((f, s));
    }

    fn recycle(&mut self, s: crate::savestate::Savestate) {
        if self.spare.len() < MAX_SPARE {
            self.spare.push(s);
        }
    }

    /// Entre dos pasos, antes del retrazado que toca. Devuelve false si el nivel se acabó al rehacer.
    fn between_steps(&mut self, top: usize, step: extern "C" fn() -> i32) -> bool {
        if let Some(m) = crate::net::poll_rollback() {
            if !self.go_back(top, step, m) {
                return false;
            }
        }
        crate::net::settle();
        let f = sys::vsync_count();
        // Lo que ya está confirmado no se vuelve a necesitar.
        let keep = crate::net::confirmed().saturating_sub(1) & !1;
        while self.states.front().is_some_and(|(g, _)| *g < keep) {
            let (_, s) = self.states.pop_front().unwrap();
            self.recycle(s);
        }
        if crate::net::needs_save(f) && self.states.back().is_none_or(|(g, _)| *g < f) {
            self.save(f);
        }
        true
    }

    /// Vuelve a la partida guardada en el retrazado `m` (o la última antes) y rehace hasta el presente sin pintar, ni
    /// presentar, ni sonar.
    fn go_back(&mut self, top: usize, step: extern "C" fn() -> i32, m: u32) -> bool {
        let Some(i) = self.states.iter().rposition(|(g, _)| *g <= m) else {
            crate::log!("rollback: no hay partida guardada para volver al retrazado {m}; se sigue (se desincronizará)");
            return true;
        };
        let t0 = std::time::Instant::now();
        let target = sys::vsync_count();
        while self.states.len() > i + 1 {
            let (_, s) = self.states.pop_back().unwrap();
            self.recycle(s);
        }
        let from = self.states[i].0;
        crate::savestate::load(&self.states[i].1);
        sys::set_resim(true);
        crate::psx::gpu::set_nodraw(true);
        let mut alive = true;
        while sys::vsync_count() < target {
            let f = sys::vsync_count();
            if f != from && crate::net::needs_save(f) {
                self.save(f);
            }
            BOUNDARY.store(true, Ordering::Relaxed);
            sys::tick();
            BOUNDARY.store(false, Ordering::Relaxed);
            if unsafe { call_on_stack(top, step) } == 0 {
                alive = false;
                break;
            }
        }
        crate::psx::gpu::set_nodraw(false);
        sys::set_resim(false);
        crate::net::note_rollback(target - from, t0.elapsed());
        alive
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
