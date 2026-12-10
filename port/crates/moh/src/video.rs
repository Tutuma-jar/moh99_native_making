//! La ventana: enseña la zona de la VRAM que la GPU manda a la pantalla (PutDispEnv) y lee el teclado.
//!
//! Teclas: flechas (cruceta), Intro (Start), Retroceso (Select), Z (✕), X (○), A (□), S (△), Q/W (L1/R1), 1/2
//! (L2/R2). El segundo jugador: I/J/K/L (cruceta), Y (Start), T (Select), N (✕), M (○), H (□), U (△), 7/8 (L1/R1), 9/0
//! (L2/R2); su mando se conecta al pulsar una de ellas. Los mandos de Windows, en `gamepad` (XInput) y `sony` (DualShock 4 y DualSense). F1 alterna entre la pantalla y la VRAM entera (para depurar). F12 guarda una captura. Escape cierra.
//!
//! Para depurar sin mirar: `MOH_SCREENSHOT=n[,m…]` guarda la pantalla en los fotogramas n, m… (`shot_<n>.bmp`, junto
//! al ejecutable), `MOH_EXIT=n` cierra en el fotograma n y `MOH_INPUT=300:down,330:cross+start/10` pulsa botones en
//! esos fotogramas (4 fotogramas, o los que diga `/n`). Botones: up down left right start select cross circle square
//! triangle l1 r1 l2 r2; con un 2 delante (`2cross`), los del mando del puerto 2.

use crate::psx::pad::btn;
use minifb::{Key, KeyRepeat, ScaleMode, Window, WindowOptions};
use std::cell::RefCell;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;

/// El menú del motor (menu.rs) está en pantalla: Escape vuelve atrás en vez de cerrar.
static MENU: AtomicBool = AtomicBool::new(false);
/// Lo que se ha escrito en la ventana (para los campos de texto del menú).
static TYPED: Mutex<Vec<char>> = Mutex::new(Vec::new());

struct Typing;

impl minifb::InputCallback for Typing {
    fn add_char(&mut self, c: u32) {
        if let Some(c) = char::from_u32(c).filter(|c| !c.is_control()) {
            let mut t = TYPED.lock().unwrap();
            if t.len() < 64 {
                t.push(c);
            }
        }
    }
}

/// Lo que lee el menú en cada fotograma.
pub struct MenuInput {
    /// Los botones del puerto 1 (teclado, mando y MOH_INPUT).
    pub buttons: u16,
    /// Lo escrito (con MOH_TYPE en las pruebas).
    pub typed: Vec<char>,
    /// Escape y Retroceso (este con repetición).
    pub esc: bool,
    pub backspace: bool,
}

pub fn set_menu(on: bool) {
    MENU.store(on, Ordering::Relaxed);
    TYPED.lock().unwrap().clear();
}

/// `MOH_TYPE=60:hola;200:1.2.3.4` escribe ese texto en esos fotogramas (para probar el menú sin manos).
fn type_script() -> Vec<(u64, String)> {
    std::env::var("MOH_TYPE")
        .ok()
        .map(|v| {
            v.split(';')
                .filter_map(|it| {
                    let (f, t) = it.split_once(':')?;
                    Some((f.trim().parse().ok()?, t.to_string()))
                })
                .collect()
        })
        .unwrap_or_default()
}

/// Como `present_screen`, para el menú: enseña `rect` de la VRAM y devuelve lo pulsado y lo escrito.
pub fn menu_frame(rect: (i32, i32, i32, i32)) -> MenuInput {
    WINDOW.with(|cell| {
        let mut cell = cell.borrow_mut();
        let Some(st) = cell.as_mut() else {
            return MenuInput { buttons: 0, typed: Vec::new(), esc: false, backspace: false };
        };
        let d = crate::psx::gpu::Display { x: rect.0, y: rect.1, w: rect.2, h: rect.3, rgb24: false, enabled: true };
        show(st, Some(d));
        let buttons = local_buttons(st, 0) as u16;
        let mut typed = std::mem::take(&mut *TYPED.lock().unwrap());
        for (f, t) in &st.typing {
            if *f == st.frame {
                typed.extend(t.chars());
            }
        }
        let w = &st.window;
        MenuInput {
            buttons,
            typed,
            esc: w.is_key_pressed(Key::Escape, KeyRepeat::No),
            backspace: w.is_key_pressed(Key::Backspace, KeyRepeat::Yes),
        }
    })
}

pub const VRAM_W: usize = 1024;
pub const VRAM_H: usize = 512;

/// La VRAM de la GPU: 1 MB, píxeles de 16 bits (5-5-5 y el bit de máscara).
pub static mut VRAM: [u16; VRAM_W * VRAM_H] = [0; VRAM_W * VRAM_H];

struct State {
    window: Window,
    buf: Vec<u32>,
    show_vram: bool,
    frame: u64,
    shots: Vec<u64>,
    exit_at: Option<u64>,
    /// (fotograma, duración, botones) de MOH_INPUT: los del puerto 1 en los 16 bits bajos y los del 2 en los altos.
    script: Vec<(u64, u64, u32)>,
    /// El mando del puerto 2 ya se ha conectado (con sus teclas, MOH_PAD2 o MOH_INPUT).
    pad2: bool,
    /// Mandos XInput conectados, y el fotograma en que se volverá a mirar los que no lo están (XInput tarda en
    /// responder por un mando que falta).
    xinput: [bool; 2],
    gamepad_probe: u64,
    /// Hay mando de Windows en el puerto 1 / 2.
    gamepads: [bool; 2],
    /// MOH_TYPE: (fotograma, texto).
    typing: Vec<(u64, String)>,
}

fn button(name: &str) -> Option<u16> {
    Some(match name {
        "up" => btn::UP,
        "down" => btn::DOWN,
        "left" => btn::LEFT,
        "right" => btn::RIGHT,
        "start" => btn::START,
        "select" => btn::SELECT,
        "cross" => btn::CROSS,
        "circle" => btn::CIRCLE,
        "square" => btn::SQUARE,
        "triangle" => btn::TRIANGLE,
        "l1" => btn::L1,
        "r1" => btn::R1,
        "l2" => btn::L2,
        "r2" => btn::R2,
        _ => return None,
    })
}

fn input_script() -> Vec<(u64, u64, u32)> {
    let Ok(v) = std::env::var("MOH_INPUT") else {
        return Vec::new();
    };
    let mut out = Vec::new();
    for item in v.split(',').map(str::trim).filter(|s| !s.is_empty()) {
        let parsed = (|| {
            let (frame, rest) = item.split_once(':')?;
            let (names, dur) = match rest.split_once('/') {
                Some((n, d)) => (n, d.parse().ok()?),
                None => (rest, 4),
            };
            let mut bits = 0;
            for n in names.split('+') {
                let n = n.to_ascii_lowercase();
                if crate::mouse::script_name(&n) {
                    continue;
                }
                bits |= match n.strip_prefix('2') {
                    Some(n) => (button(n)? as u32) << 16,
                    None => button(&n)? as u32,
                };
            }
            Some((frame.parse().ok()?, dur, bits))
        })();
        match parsed {
            Some(e) => out.push(e),
            None => crate::log!("MOH_INPUT: no entiendo «{item}»"),
        }
    }
    out
}

/// Guarda `buf` (w×h, 0RGB) como BMP de 24 bits.
fn save_bmp(path: &std::path::Path, buf: &[u32], w: usize, h: usize) -> std::io::Result<()> {
    let row = (w * 3 + 3) & !3;
    let size = 54 + row * h;
    let mut out = Vec::with_capacity(size);
    out.extend_from_slice(b"BM");
    out.extend_from_slice(&(size as u32).to_le_bytes());
    out.extend_from_slice(&0u32.to_le_bytes());
    out.extend_from_slice(&54u32.to_le_bytes());
    out.extend_from_slice(&40u32.to_le_bytes());
    out.extend_from_slice(&(w as i32).to_le_bytes());
    out.extend_from_slice(&(-(h as i32)).to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes());
    out.extend_from_slice(&24u16.to_le_bytes());
    out.extend_from_slice(&[0u8; 24]);
    for y in 0..h {
        for x in 0..w {
            let p = buf[y * w + x];
            out.extend_from_slice(&[p as u8, (p >> 8) as u8, (p >> 16) as u8]);
        }
        out.resize(out.len() + row - w * 3, 0);
    }
    std::fs::write(path, out)
}

fn env_frames(name: &str) -> Vec<u64> {
    std::env::var(name).map(|v| v.split(',').filter_map(|s| s.trim().parse().ok()).collect()).unwrap_or_default()
}

thread_local! {
    static WINDOW: RefCell<Option<State>> = const { RefCell::new(None) };
}

#[link(name = "user32")]
extern "system" {
    fn ShowWindow(hwnd: isize, cmd: i32) -> i32;
    fn SetWindowsHookExW(id: i32, f: unsafe extern "system" fn(i32, usize, isize) -> isize, module: isize, thread: u32) -> isize;
    fn CallNextHookEx(hook: isize, code: i32, w: usize, l: isize) -> isize;
    fn EnumDisplaySettingsW(device: *const u16, mode: u32, devmode: *mut u8) -> i32;
}

#[link(name = "kernel32")]
extern "system" {
    fn GetCurrentThreadId() -> u32;
}

/// CREATESTRUCTW (32 bits): lo que `HCBT_CREATEWND` deja cambiar antes de crear la ventana.
#[repr(C)]
struct CreateStruct {
    params: usize,
    instance: isize,
    menu: isize,
    parent: isize,
    cy: i32,
    cx: i32,
    y: i32,
    x: i32,
    style: u32,
    name: usize,
    class: usize,
    ex_style: u32,
}

/// El gancho CBT de `MOH_HIDDEN`: las ventanas de este hilo se crean sin `WS_VISIBLE`, con `WS_EX_NOACTIVATE` y fuera
/// de la barra de tareas (`WS_EX_TOOLWINDOW`), y ninguna se activa (`HCBT_ACTIVATE` devuelve 1). Así no le quitan el
/// foco a nadie, ni un instante.
unsafe extern "system" fn hidden_hook(code: i32, w: usize, l: isize) -> isize {
    const HCBT_CREATEWND: i32 = 3;
    const HCBT_ACTIVATE: i32 = 5;
    const WS_VISIBLE: u32 = 0x1000_0000;
    const WS_EX_NOACTIVATE: u32 = 0x0800_0000;
    const WS_EX_TOOLWINDOW: u32 = 0x80;
    const WS_EX_APPWINDOW: u32 = 0x4_0000;
    match code {
        HCBT_CREATEWND => {
            let cs = *(l as *const *mut CreateStruct);
            if !cs.is_null() {
                (*cs).style &= !WS_VISIBLE;
                (*cs).ex_style = ((*cs).ex_style | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) & !WS_EX_APPWINDOW;
            }
            0
        }
        HCBT_ACTIVATE => 1,
        _ => CallNextHookEx(0, code, w, l),
    }
}

/// `MOH_HIDDEN=1` (para las pruebas sin manos): la ventana nunca se ve ni se activa, así que no se pone delante de lo
/// que esté haciendo el usuario ni le quita el foco. El juego corre igual y MOH_SCREENSHOT funciona igual.
fn hidden() -> bool {
    std::env::var_os("MOH_HIDDEN").is_some_and(|v| v != "0")
}

/// Por si la ventana se enseña después de crearla (minifb lo hace): se vuelve a esconder (sin activarse: el gancho no
/// lo deja).
fn hide_window(w: &Window) {
    use raw_window_handle::HasWindowHandle;
    let Ok(h) = w.window_handle() else { return };
    let raw_window_handle::RawWindowHandle::Win32(h) = h.as_raw() else { return };
    unsafe {
        ShowWindow(h.hwnd.get(), 0); // SW_HIDE
    }
}

pub fn init() {
    let hidden = hidden();
    if hidden {
        const WH_CBT: i32 = 5;
        // El gancho se queda puesto: también vale para las ventanas que abra luego la tarjeta gráfica en este hilo.
        if unsafe { SetWindowsHookExW(WH_CBT, hidden_hook, 0, GetCurrentThreadId()) } == 0 {
            crate::log!("ventana: no puedo poner el gancho de MOH_HIDDEN");
        }
    }
    // En panorámico la ventana es 16:9 desde el principio: los menús, los vídeos y las pantallas de carga se enseñan en
    // 4:3 en medio, con bandas negras a los lados, y las misiones la llenan.
    let wide = std::env::var("MOH_WIDE").is_ok_and(|v| v != "0" && !v.is_empty());
    let mut w = Window::new(
        "Medal of Honor (puerto nativo)",
        if wide { 854 } else { 640 },
        480,
        WindowOptions { resize: true, scale_mode: ScaleMode::AspectRatioStretch, ..WindowOptions::default() },
    )
    .expect("no puedo abrir la ventana");
    w.set_target_fps(0);
    w.set_input_callback(Box::new(Typing));
    if hidden {
        hide_window(&w);
    }
    crate::gfx::init(&w);
    let state = State {
        window: w,
        buf: Vec::new(),
        show_vram: false,
        frame: 0,
        shots: env_frames("MOH_SCREENSHOT"),
        exit_at: env_frames("MOH_EXIT").first().copied(),
        script: input_script(),
        pad2: std::env::var_os("MOH_PAD2").is_some(),
        xinput: [false; 2],
        gamepad_probe: 0,
        gamepads: [false; 2],
        typing: type_script(),
    };
    WINDOW.with(|cell| *cell.borrow_mut() = Some(state));
    init_pacing();
}

// ---------------------------------------------------------------------------------------------------------------
// Pantallas de más de 60 Hz.
//
// El juego enseña una imagen por retrazado (60 por segundo). En una pantalla de 144 Hz eso es una imagen cada 2 o 3
// refrescos, a saltos; en una de 59,94, de vez en cuando se pierde una. Con la GPU por tarjeta y los fotogramas
// intermedios (interp.rs), mientras el reloj espera al siguiente retrazado (`wait_until`) se pintan más imágenes
// intermedias, una por refresco de la pantalla, según el tiempo real: el movimiento sigue el ritmo de la pantalla.
// Cuesta un retrazado más de retraso (interp.rs, `lag`), así que solo se pone desde 75 Hz (MOH_HZ=n dice los de la
// pantalla; MOH_HZ=60, como siempre).

/// Refrescos por segundo de la pantalla para las imágenes de más; 0, ninguna.
static HZ: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
/// Cuándo se enseñó la última imagen (para espaciar las de más).
static LAST_PRESENT: Mutex<Option<std::time::Instant>> = Mutex::new(None);

/// Los Hz de la pantalla principal, según Windows.
fn monitor_hz() -> u32 {
    // DEVMODEW: 220 bytes; dmSize en 68, dmDisplayFrequency en 184.
    let mut dm = [0u8; 220];
    dm[68..70].copy_from_slice(&220u16.to_le_bytes());
    const ENUM_CURRENT_SETTINGS: u32 = 0xFFFF_FFFF;
    if unsafe { EnumDisplaySettingsW(std::ptr::null(), ENUM_CURRENT_SETTINGS, dm.as_mut_ptr()) } == 0 {
        return 0;
    }
    u32::from_le_bytes(dm[184..188].try_into().unwrap())
}

fn init_pacing() {
    let hz = std::env::var("MOH_HZ").ok().and_then(|v| v.trim().parse().ok()).unwrap_or_else(monitor_hz);
    let on = crate::gfx::active() && hz >= 75 && !crate::clock::is_fast();
    crate::log!("pantalla: {hz} Hz{}", if on { "; imágenes intermedias a su ritmo" } else { "" });
    HZ.store(if on { hz.min(500) } else { 0 }, Ordering::Relaxed);
    crate::interp::set_lag(on);
}

/// Para clock.rs: espera a `target`. Con una pantalla de más de 60 Hz, mientras tanto enseña imágenes intermedias.
pub fn wait_until(target: std::time::Instant) {
    use std::time::{Duration, Instant};
    let hz = HZ.load(Ordering::Relaxed);
    if hz == 0 || !crate::interp::lag() {
        let now = Instant::now();
        if target > now {
            std::thread::sleep(target - now);
        }
        return;
    }
    let per = Duration::from_secs_f64(1.0 / hz as f64);
    loop {
        let now = Instant::now();
        if now >= target {
            return;
        }
        let last = LAST_PRESENT.lock().unwrap().unwrap_or(now);
        let next = (last + per).max(now);
        // La siguiente no da tiempo antes del retrazado (que enseña la suya): se espera a él.
        if next + per / 2 >= target {
            std::thread::sleep(target - now);
            return;
        }
        if next > now {
            std::thread::sleep(next - now);
        }
        present_extra();
    }
}

/// Una imagen intermedia de más (`wait_until`).
fn present_extra() {
    WINDOW.with(|cell| {
        let Ok(mut cell) = cell.try_borrow_mut() else { return };
        let Some(st) = cell.as_mut() else { return };
        if st.show_vram {
            return;
        }
        let d = crate::psx::gpu::display();
        if let Some((x, y)) = crate::interp::present_extra(1.0 / 60.0) {
            let show = crate::gfx::Show { x, y, w: d.w, h: d.h, rgb24: d.rgb24, enabled: d.enabled, vram: false };
            let (ww, wh) = st.window.get_size();
            crate::gfx::present(&show, ww, wh);
        }
        *LAST_PRESENT.lock().unwrap() = Some(std::time::Instant::now());
    });
}

fn c5to8(c: u16) -> u32 {
    ((c << 3) | (c >> 2)) as u32
}

fn rgb(p: u16) -> u32 {
    (c5to8(p & 0x1F) << 16) | (c5to8((p >> 5) & 0x1F) << 8) | c5to8((p >> 10) & 0x1F)
}

/// Pinta la pantalla en la ventana, atiende sus eventos y pasa el teclado al mando. Si se cierra, se acaba.
pub fn present() {
    WINDOW.with(|cell| {
        let mut cell = cell.borrow_mut();
        let Some(st) = cell.as_mut() else { return };
        // Al rehacer un retrazado (rollback) ni se enseña ni se lee la entrada: los mandos ya se saben (net.rs).
        if crate::psx::sys::resim() && crate::net::resim_frame() {
            let (b, mice) = crate::net::input(0, crate::mouse::Mouse::default(), &mut || true);
            let (b, _, mice) = crate::replay::input(b, true, mice);
            crate::mouse::apply(mice);
            crate::psx::pad::update(b as u16, Some((b >> 16) as u16));
            return;
        }
        show(st, None);
        input(st);
    });
}

/// Para las pantallas propias del motor (la sala de espera, lobby.rs), fuera del reloj del juego: enseña `rect` de la
/// VRAM (x, y, ancho, alto) y devuelve los botones de este PC (el puerto 1 en los 16 bits bajos y el 2, sus teclas y su
/// mando, en los altos), sin pasar por la red ni por la grabación.
pub fn present_screen(rect: (i32, i32, i32, i32)) -> u32 {
    WINDOW.with(|cell| {
        let mut cell = cell.borrow_mut();
        let Some(st) = cell.as_mut() else { return 0 };
        let d = crate::psx::gpu::Display { x: rect.0, y: rect.1, w: rect.2, h: rect.3, rgb24: false, enabled: true };
        show(st, Some(d));
        local_buttons(st, 0)
    })
}

/// Pinta en la ventana lo que enseña la GPU, o `over`, y atiende sus eventos (capturas, F1, cerrar, MOH_EXIT).
fn show(st: &mut State, over: Option<crate::psx::gpu::Display>) {
    {
        let w = &mut st.window;
        // Esc ya no cierra el juego: vuelve atrás o pausa (`local_buttons`).
        if !w.is_open() {
            crate::log!("ventana cerrada");
            crate::net::bye();
            std::process::exit(0);
        }
        if w.is_key_pressed(Key::F1, KeyRepeat::No) {
            st.show_vram = !st.show_vram;
        }
        let vram = unsafe { &*std::ptr::addr_of!(VRAM) };
        if w.is_key_pressed(Key::F3, KeyRepeat::No) {
            crate::gfx::fullview_toggle();
        }
        let mut d = over.unwrap_or_else(crate::psx::gpu::display);
        // Pantalla propia en la pantalla partida: el juego pone la pantalla en (0, 0) y aquí se enseña la vista de
        // este jugador.
        if let Some(y) = crate::gfx::fullview_y().filter(|_| over.is_none()) {
            if d.y == 0 {
                d.y = y;
            }
        }
        let shot = st.shots.contains(&(st.frame + 1)) || w.is_key_pressed(Key::F12, KeyRepeat::No);
        let (mut bw, mut bh) = (0, 0);
        if crate::gfx::active() {
            // La GPU pinta la ventana; minifb solo atiende sus eventos.
            let show = crate::gfx::Show {
                x: d.x,
                y: d.y,
                w: d.w,
                h: d.h,
                rgb24: d.rgb24,
                enabled: d.enabled,
                vram: st.show_vram,
            };
            let (ww, wh) = w.get_size();
            if over.is_none() && !st.show_vram {
                crate::interp::before_present(d.x, d.y);
            }
            crate::gfx::present(&show, ww, wh);
            *LAST_PRESENT.lock().unwrap() = Some(std::time::Instant::now());
            w.update();
            st.buf.clear();
            if shot {
                if let Some((buf, cw, ch)) = crate::gfx::capture(&show) {
                    st.buf = buf;
                    bw = cw;
                    bh = ch;
                }
            }
        }
        if !crate::gfx::active() || (shot && st.buf.is_empty()) {
            self::draw_soft(st, vram, &d, &mut bw, &mut bh);
            if !crate::gfx::active() {
                let _ = st.window.update_with_buffer(&st.buf, bw, bh);
            }
        }
        st.frame += 1;
        if shot {
            if let Some(dir) = std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.to_path_buf())) {
                let path = dir.join(format!("shot_{}.bmp", st.frame));
                match save_bmp(&path, &st.buf, bw, bh) {
                    Ok(()) => crate::log!("captura: {}", path.display()),
                    Err(e) => crate::log!("captura: no puedo escribir {}: {e}", path.display()),
                }
            }
        }
        if st.exit_at == Some(st.frame) {
            crate::log!("MOH_EXIT: fotograma {}", st.frame);
            crate::net::bye();
            std::process::exit(0);
        }
    }
}

/// La pantalla (o la VRAM entera) desde la VRAM de la consola, en `st.buf`.
fn draw_soft(
    st: &mut State,
    vram: &[u16; VRAM_W * VRAM_H],
    d: &crate::psx::gpu::Display,
    bw: &mut usize,
    bh: &mut usize,
) {
    {
        if st.show_vram {
            *bw = VRAM_W;
            *bh = VRAM_H;
            st.buf.resize(VRAM_W * VRAM_H, 0);
            for (o, &p) in st.buf.iter_mut().zip(vram.iter()) {
                *o = rgb(p);
            }
        } else {
            *bw = d.w.clamp(1, VRAM_W as i32) as usize;
            *bh = d.h.clamp(1, VRAM_H as i32) as usize;
            let (bw, bh) = (*bw, *bh);
            st.buf.resize(bw * bh, 0);
            for y in 0..bh {
                let row = ((d.y as usize + y) & (VRAM_H - 1)) * VRAM_W;
                for x in 0..bw {
                    st.buf[y * bw + x] = if !d.enabled {
                        0
                    } else if d.rgb24 {
                        // 24 bits: 3 bytes por píxel sobre las palabras de 16 de la fila
                        let b = d.x as usize * 2 + x * 3;
                        let byte = |k: usize| {
                            let h = vram[row + ((k / 2) & (VRAM_W - 1))];
                            if k & 1 == 0 {
                                h & 0xFF
                            } else {
                                h >> 8
                            }
                        };
                        ((byte(b) as u32) << 16) | ((byte(b + 1) as u32) << 8) | byte(b + 2) as u32
                    } else {
                        rgb(vram[row + ((d.x as usize + x) & (VRAM_W - 1))])
                    };
                }
            }
        }
    }
}

/// Pasa el teclado, los mandos y MOH_INPUT a los mandos de la consola.
fn input(st: &mut State) {
    let player = crate::net::local_player();
    let (mouse_buttons, mouse) = crate::mouse::poll(&mut st.window, st.frame, player);
    let b = local_buttons(st, mouse_buttons);
    // En red, lo de este PC (sus teclas y su mando, los del puerto 1) va a su jugador, y lo del otro llega por la red.
    let (b, pad2, mice) = if crate::net::active() {
        let w = &mut st.window;
        let (b, mice) = crate::net::input(b as u16, mouse, &mut || {
            w.update();
            w.is_open()
        });
        (b, true, mice)
    } else {
        (b, st.pad2 || st.gamepads[1], [mouse, crate::mouse::Mouse::default()])
    };
    let (b, pad2, mice) = crate::replay::input(b, pad2, mice);
    crate::mouse::apply(mice);
    crate::psx::pad::update(b as u16, pad2.then_some((b >> 16) as u16));
}

/// Los botones de este PC: el teclado (las teclas del jugador 2 en los 16 bits altos), los mandos, MOH_INPUT y los del
/// ratón (`mouse_buttons`, del puerto 1).
fn local_buttons(st: &mut State, mouse_buttons: u16) -> u32 {
    let w = &st.window;
    // Con el modo ratón en una misión, A, S, Q, W, 1 y 2 son suyas (WASD y lo demás, mouse.rs).
    let modern = crate::mouse::active();
    let keys = [
        (Key::Up, btn::UP),
        (Key::Down, btn::DOWN),
        (Key::Left, btn::LEFT),
        (Key::Right, btn::RIGHT),
        (Key::Backspace, btn::SELECT),
        (Key::Z, btn::CROSS),
        (Key::X, btn::CIRCLE),
        (Key::A, btn::SQUARE),
        (Key::S, btn::TRIANGLE),
        (Key::Q, btn::L1),
        (Key::W, btn::R1),
        (Key::Key1, btn::L2),
        (Key::Key2, btn::R2),
    ];
    let keys2 = [
        (Key::I, btn::UP),
        (Key::K, btn::DOWN),
        (Key::J, btn::LEFT),
        (Key::L, btn::RIGHT),
        (Key::Y, btn::START),
        (Key::T, btn::SELECT),
        (Key::N, btn::CROSS),
        (Key::M, btn::CIRCLE),
        (Key::H, btn::SQUARE),
        (Key::U, btn::TRIANGLE),
        (Key::Key7, btn::L1),
        (Key::Key8, btn::R1),
        (Key::Key9, btn::L2),
        (Key::Key0, btn::R2),
    ];
    let mut b: u32 = mouse_buttons as u32;
    // Intro acepta y Esc vuelve atrás, en todas las pantallas: los menús del juego aceptan con ✕ (casi todos también
    // con START, pero no los de la tarjeta de memoria; en el briefing ✕ vuelve a la página anterior y solo START sigue:
    // Intro pulsa los dos, y donde valen los dos hacen lo mismo) y vuelven con △; en la misión, START pausa y, en la
    // pausa, ✕ elige y START la cierra (ahí Intro es solo ✕: con START, «salir» no se podía elegir).
    let (enter, esc) = match crate::mouse::screen() {
        crate::mouse::Screen::Menu => (btn::CROSS | btn::START, btn::TRIANGLE),
        crate::mouse::Screen::Play => (btn::START, btn::START),
        crate::mouse::Screen::Paused => (btn::CROSS, btn::START),
    };
    if w.is_key_down(Key::Enter) {
        b |= enter as u32;
    }
    if w.is_key_down(Key::Escape) {
        b |= esc as u32;
    }
    for (k, bit) in keys {
        if modern && matches!(k, Key::A | Key::S | Key::Q | Key::W | Key::Key1 | Key::Key2) {
            continue;
        }
        if w.is_key_down(k) {
            b |= bit as u32;
        }
    }
    for (k, bit) in keys2 {
        if w.is_key_down(k) {
            b |= (bit as u32) << 16;
        }
    }
    for &(f, d, bits) in &st.script {
        if st.frame >= f && st.frame < f + d {
            b |= bits;
        }
    }
    // Los mandos de Windows: los que faltan se vuelven a buscar cada segundo.
    let probe = st.frame >= st.gamepad_probe;
    if probe {
        st.gamepad_probe = st.frame + 60;
    }
    // Puerto 1 y 2: los mandos XInput conectados y, detrás, los de Sony (sony.rs).
    let mut pads = Vec::new();
    for i in 0..2 {
        if st.xinput[i] || probe {
            let pad = crate::gamepad::read(i as u32);
            st.xinput[i] = pad.is_some();
            pads.extend(pad);
        }
    }
    pads.extend(crate::sony::read());
    for (i, pad) in pads.iter().take(2).enumerate() {
        b |= (*pad as u32) << (16 * i);
    }
    st.gamepads = [!pads.is_empty(), pads.len() > 1];
    if b >> 16 != 0 && !st.pad2 && !crate::net::active() {
        crate::log!("mando 2 conectado");
        st.pad2 = true;
    }
    b
}
