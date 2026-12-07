//! libetc y libapi: el reloj del vídeo (VSync) y sus callbacks.
//!
//! En la consola, VSync(0) esperaba al siguiente retrazado vertical (60 Hz en NTSC). Aquí avanza el reloj del juego
//! un retrazado (clock.rs, que espera a que pase ese tiempo de verdad), presenta el fotograma, lee la entrada y llama
//! al callback que haya puesto el juego, que es lo que hacía la interrupción.

use std::sync::atomic::{AtomicU32, Ordering};

static TICKS: AtomicU32 = AtomicU32::new(0);

/// Se están rehaciendo retrazados (rollback, step.rs): no se presenta, no suena y no se espera al tiempo real.
static RESIM: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

pub fn resim() -> bool {
    RESIM.load(Ordering::Relaxed)
}

pub fn set_resim(on: bool) {
    RESIM.store(on, Ordering::Relaxed);
}

/// Para los savestates (savestate.rs): la cuenta de retrazados y las miradas al contador desde el último.
pub fn save() -> (u32, u32) {
    unsafe { (TICKS.load(Ordering::Relaxed), POLLS) }
}

pub fn load(s: (u32, u32)) {
    TICKS.store(s.0, Ordering::Relaxed);
    unsafe { POLLS = s.1 }
}

/// Retrazados que han pasado (el vigilante de crash.rs mira que avance).
pub fn vsync_count() -> u32 {
    TICKS.load(Ordering::Relaxed)
}
static mut VSYNC_CB: Option<extern "C" fn()> = None;
/// Veces que se ha mirado el contador (`VSync(-1)`) desde el último retrazado.
static mut POLLS: u32 = 0;
/// Las que hacen falta para que llegue el retrazado (ver `poll`).
const POLLS_PER_VSYNC: u32 = 5;

/// Un retrazado: lo que en la consola hacía la interrupción (y aquí además presentar, el sonido, las huellas y la red).
pub fn tick() {
    unsafe {
        let mut prof = profile();
        let t0 = prof.as_mut().map(|p| p.mark());
        POLLS = 0;
        let n = TICKS.load(Ordering::Relaxed);
        crate::replay::on_vsync(n);
        crate::net::on_vsync(n);
        let t1 = prof.is_some().then(std::time::Instant::now);
        crate::clock::advance(crate::clock::FRAME);
        let t2 = prof.is_some().then(std::time::Instant::now);
        let n = TICKS.fetch_add(1, Ordering::Relaxed) + 1;
        crate::psx::gpu::nodraw_test(n);
        crate::debug::tick(n);
        crate::video::present();
        let t3 = prof.is_some().then(std::time::Instant::now);
        crate::psx::spu::pump();
        if let (Some(p), Some(t0), Some(t1), Some(t2), Some(t3)) = (prof, t0, t1, t2, t3) {
            p.add(n, t1 - t0, t3 - t2, t3.elapsed());
        }
        if let Some(cb) = VSYNC_CB {
            cb();
        }
    }
}

/// `MOH_PROFILE=1`: cada 600 retrazados, moh.log dice en qué se va el tiempo de cada uno, de media: el juego (entre un
/// retrazado y el siguiente: su lógica, el dibujo y el rasterizador de la VRAM), las huellas, presentar y el sonido.
struct Profile {
    since: std::time::Instant,
    game: std::time::Duration,
    hash: std::time::Duration,
    present: std::time::Duration,
    sound: std::time::Duration,
    worst_game: std::time::Duration,
    /// De lo del juego, lo que se va en DrawOTag (el rasterizador de la VRAM y el espejo de la GPU).
    raster: std::time::Duration,
    count: u32,
}

/// DrawOTag (gpu.rs) cuenta lo que tarda, para el perfil.
pub fn add_raster(d: std::time::Duration) {
    if let Some(p) = profile() {
        p.raster += d;
    }
}

impl Profile {
    /// Fin del trabajo del juego de este retrazado.
    fn mark(&mut self) -> std::time::Instant {
        let now = std::time::Instant::now();
        let g = now - self.since;
        self.game += g;
        self.worst_game = self.worst_game.max(g);
        now
    }

    fn add(&mut self, n: u32, hash: std::time::Duration, present: std::time::Duration, sound: std::time::Duration) {
        self.hash += hash;
        self.present += present;
        self.sound += sound;
        self.count += 1;
        self.since = std::time::Instant::now();
        if n % 600 == 0 {
            let ms = |d: std::time::Duration| d.as_secs_f64() * 1000.0 / self.count as f64;
            crate::log!(
                "perfil: retrazado {n}: juego {:.2} ms (peor {:.2}; dibujar la tabla {:.2}), huellas {:.2}, presentar {:.2},                  sonido {:.2}",
                ms(self.game),
                self.worst_game.as_secs_f64() * 1000.0,
                ms(self.raster),
                ms(self.hash),
                ms(self.present),
                ms(self.sound)
            );
            *self = Profile::new();
        }
    }

    fn new() -> Profile {
        Profile {
            since: std::time::Instant::now(),
            game: Default::default(),
            hash: Default::default(),
            present: Default::default(),
            sound: Default::default(),
            worst_game: Default::default(),
            raster: Default::default(),
            count: 0,
        }
    }
}

fn profile() -> Option<&'static mut Profile> {
    static mut P: Option<Profile> = None;
    static ON: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    if !*ON.get_or_init(|| std::env::var_os("MOH_PROFILE").is_some()) {
        return None;
    }
    unsafe { Some((*std::ptr::addr_of_mut!(P)).get_or_insert_with(Profile::new)) }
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

/// Cuando el motor lleva el bucle (step.rs): una mirada al contador como `VSync(-1)`, pero si con ella llega el
/// retrazado, no lo hace: devuelve 1 y el juego vuelve al motor, que lo hace (`tick`) y le devuelve el control.
#[no_mangle]
pub extern "C" fn port_vsync_poll() -> i32 {
    unsafe {
        POLLS += 1;
        (POLLS >= POLLS_PER_VSYNC) as i32
    }
}

/// La cuenta de retrazados, sin mirarla (sin contar como una mirada de `VSync(-1)`).
#[no_mangle]
pub extern "C" fn port_vsync_count() -> i32 {
    TICKS.load(Ordering::Relaxed) as i32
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
