//! Ratón y teclado como en los shooters de PC, solo en las misiones (LEVEL y LEVEL2P). Se enciende con `MOH_MOUSE=1` y
//! se enciende y apaga en marcha con F2. Mueve al jugador de este PC: el 1 o, en red (net.rs), el que le toque; el juego
//! lleva el ratón de cada jugador por separado.
//!
//! - El ratón gira la vista y la mira se queda quieta (src/level/port_mouse.h, bajo PORT en los dos player.c): el C
//!   pide en cada fotograma lo que se ha movido (`port_mouse_look`). Apuntando va más despacio, para afinar.
//! - El teclado y los botones del ratón se convierten en los botones del mando que el esquema de control elegido en el
//!   juego usa para cada cosa (`g_CtlActMask`, `g_CtlDigital`): W/S andan, A/D se desplazan de lado, el botón izquierdo
//!   dispara, el derecho apunta, Espacio salta, C o Control se agacha, E o R usan y recargan, Q o la rueda cambian de
//!   arma y Esc pausa (en vez de cerrar). Así todo lo demás (escaleras, asomarse al apuntar…) es el juego tal cual.
//! - Cambia lo que hace el juego, así que lo que se ha movido el ratón y si el modo está puesto van en las grabaciones
//!   (replay.rs), y con `MOH_INPUT` se puede mover sin ratón: `1500:mx=40/30` (40 cuentas a la derecha en cada
//!   retrazado, durante 30), `my=…`, y `lmb`, `rmb`, `kw`, `ka`, `ks`, `kd` (los botones y teclas).
//!
//! `MOH_MOUSE_SENS` multiplica la sensibilidad (1: 0,05° por cuenta, 40° por pulgada a 800 ppp) y
//! `MOH_MOUSE_INVERT=1` invierte el eje vertical.

use minifb::{Key, KeyRepeat, Window};
use raw_window_handle::{HasWindowHandle, RawWindowHandle};

/// Unidades de ángulo del juego (16.16, 4096 por vuelta) por cuenta del ratón con la sensibilidad 1: 0,05°.
const UNITS_PER_COUNT: f64 = 0.05 * 4096.0 / 360.0 * 65536.0;
/// Retrazados que se guarda el movimiento sin que el juego lo pida (en la pausa, en los menús): luego se tira.
const STALE: u32 = 4;

#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct Mouse {
    /// El modo ratón está puesto.
    pub on: bool,
    /// Lo que se ha movido en este retrazado, en unidades de ángulo del juego.
    pub dx: i32,
    pub dy: i32,
}

struct State {
    /// Lo pide la configuración o F2.
    want: bool,
    /// Hay una misión cargada: 1 LEVEL, 2 LEVEL2P.
    level: u8,
    sens: f64,
    invert: bool,
    /// El cursor está capturado (escondido y en el centro de la ventana).
    captured: bool,
    /// Por jugador: lo que se ha movido desde la última vez que el juego lo pidió, y los retrazados desde entonces.
    acc: [(i32, i32); 2],
    age: [u32; 2],
    /// Por jugador, lo que vale para el juego (de la entrada, de la red o de la grabación).
    on: [bool; 2],
    /// Retrazados que le quedan a la pulsación de cambiar de arma de la rueda.
    wheel: u32,
    /// MOH_INPUT: (retrazado, duración, dx, dy, botones del ratón y teclas: bit 0 lmb, 1 rmb, 2 kw, 3 ka, 4 ks, 5 kd).
    script: Vec<(u64, u64, i32, i32, u8)>,
    /// Para la mira inmediata (`ahead`), solo de la imagen: por jugador, todo lo movido y todo lo que el juego ya ha
    /// gastado (o se ha tirado), y lo último que dijo el C del ratón (por cuánto divide y el cabeceo que quedó).
    moved: [(i64, i64); 2],
    used: [(i64, i64); 2],
    div: [i32; 2],
    pitch: [i32; 2],
    /// El último jugador cuyo ratón pidió el C (al que se refiere `port_mouse_seen`).
    asked: usize,
    /// El jugador de este PC (el que enseña la pantalla).
    local: usize,
}

static mut STATE: Option<State> = None;

/// Para los savestates (savestate.rs): lo que el juego nota del ratón (lo movido sin pedir, desde cuándo, si el modo
/// está puesto en cada jugador y la rueda).
pub type Snap = ([(i32, i32); 2], [u32; 2], [bool; 2], u32);

pub fn save() -> Snap {
    let s = state();
    (s.acc, s.age, s.on, s.wheel)
}

pub fn load(v: &Snap) {
    let s = state();
    (s.acc, s.age, s.on, s.wheel) = *v;
    // Lo que queda sin gastar vuelve a ser lo de la foto.
    for p in 0..2 {
        s.used[p] = (s.moved[p].0 - s.acc[p].0 as i64, s.moved[p].1 - s.acc[p].1 as i64);
    }
}

fn state() -> &'static mut State {
    unsafe {
        (*std::ptr::addr_of_mut!(STATE)).get_or_insert_with(|| State {
            want: std::env::var("MOH_MOUSE").is_ok_and(|v| v != "0" && !v.is_empty()),
            level: 0,
            sens: std::env::var("MOH_MOUSE_SENS").ok().and_then(|v| v.parse().ok()).unwrap_or(1.0),
            invert: std::env::var("MOH_MOUSE_INVERT").is_ok_and(|v| v == "1"),
            captured: false,
            acc: [(0, 0); 2],
            age: [0; 2],
            on: [false; 2],
            wheel: 0,
            script: script(),
            moved: [(0, 0); 2],
            used: [(0, 0); 2],
            div: [1; 2],
            pitch: [0; 2],
            asked: 0,
            local: 0,
        })
    }
}

fn script() -> Vec<(u64, u64, i32, i32, u8)> {
    let Ok(v) = std::env::var("MOH_INPUT") else { return Vec::new() };
    let mut out = Vec::new();
    for item in v.split(',').map(str::trim) {
        let Some((frame, rest)) = item.split_once(':') else { continue };
        let (names, dur) = match rest.split_once('/') {
            Some((n, d)) => (n, d.parse().unwrap_or(4)),
            None => (rest, 4),
        };
        let (mut dx, mut dy, mut bits, mut any) = (0, 0, 0u8, false);
        for n in names.split('+') {
            let n = n.to_ascii_lowercase();
            if let Some(v) = n.strip_prefix("mx=") {
                dx = v.parse().unwrap_or(0);
            } else if let Some(v) = n.strip_prefix("my=") {
                dy = v.parse().unwrap_or(0);
            } else if let Some(i) = ["lmb", "rmb", "kw", "ka", "ks", "kd"].iter().position(|k| *k == n) {
                bits |= 1 << i;
            } else {
                continue;
            }
            any = true;
        }
        if let (true, Ok(f)) = (any, frame.parse()) {
            out.push((f, dur, dx, dy, bits));
        }
    }
    out
}

/// Si `name` es algo que entiende este módulo en MOH_INPUT (video.rs no lo toma por un botón).
pub fn script_name(name: &str) -> bool {
    let n = name.to_ascii_lowercase();
    n.starts_with("mx=") || n.starts_with("my=") || ["lmb", "rmb", "kw", "ka", "ks", "kd"].contains(&n.as_str())
}

/// Al cargar un overlay.
pub fn on_overlay(file: &str) {
    let s = state();
    s.level = match file {
        "LEVEL.BIN" => 1,
        "LEVEL2P.BIN" => 2,
        _ => 0,
    };
    s.acc = [(0, 0); 2];
    s.used = s.moved;
}

extern "C" {
    static level__g_Paused: i32;
    static level2p__g_Paused: i32;
}

/// Dónde está el jugador, para las teclas que hacen lo mismo en todas las pantallas (Intro y Esc, video.rs).
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Screen {
    /// Los menús de la shell (y los del motor).
    Menu,
    /// Una misión, jugando.
    Play,
    /// Una misión, en la pausa.
    Paused,
}

pub fn screen() -> Screen {
    let paused = unsafe {
        match state().level {
            1 => level__g_Paused != 0,
            2 => level2p__g_Paused != 0,
            _ => return Screen::Menu,
        }
    };
    if paused {
        Screen::Paused
    } else {
        Screen::Play
    }
}

/// El modo ratón manda en el teclado (hay misión y está pedido): video.rs deja entonces las teclas que chocan.
pub fn active() -> bool {
    let s = state();
    s.want && s.level != 0
}

// Los controles del juego (src/level/control.c), del overlay cargado.
#[repr(C)]
#[derive(Clone, Copy)]
struct Ctl {
    btn_neg: u32,
    btn_pos: u32,
    rest: [u32; 11],
}

extern "C" {
    static level__g_CtlActMask: [[u32; 9]; 2];
    static level2p__g_CtlActMask: [[u32; 9]; 2];
    static level__g_CtlDigital: [[Ctl; 4]; 2];
    static level2p__g_CtlDigital: [[Ctl; 4]; 2];
}

const CTL_FIRE: usize = 0;
const CTL_JUMP: usize = 1;
const CTL_HOLSTER: usize = 2;
const CTL_CROUCH: usize = 3;
const CTL_ACTION: usize = 5;
const CTL_PAUSE: usize = 6;
const CTL_AIM: usize = 8;
const AXIS_WALK: usize = 0;
const AXIS_STRAFE: usize = 1;

#[link(name = "user32")]
extern "system" {
    fn GetForegroundWindow() -> isize;
    fn GetCursorPos(p: *mut [i32; 2]) -> i32;
    fn SetCursorPos(x: i32, y: i32) -> i32;
    fn GetClientRect(hwnd: isize, r: *mut [i32; 4]) -> i32;
    fn ClientToScreen(hwnd: isize, p: *mut [i32; 2]) -> i32;
    fn GetAsyncKeyState(key: i32) -> i16;
}

fn hwnd(w: &Window) -> Option<isize> {
    match w.window_handle().ok()?.as_raw() {
        RawWindowHandle::Win32(h) => Some(h.hwnd.get()),
        _ => None,
    }
}

/// En cada retrazado, desde video.rs: F2, el cursor, y los botones del mando del jugador `player` (0 o 1: el de este
/// PC) y el movimiento del ratón (antes de pasar por la red y la grabación).
pub fn poll(w: &mut Window, frame: u64, player: usize) -> (u16, Mouse) {
    let s = state();
    s.local = player.min(1);
    if w.is_key_pressed(Key::F2, KeyRepeat::No) {
        s.want = !s.want;
        crate::log!("modo ratón: {}", if s.want { "sí" } else { "no" });
    }
    let active = s.want && s.level != 0;
    let hwnd = hwnd(w);
    let focused = hwnd.is_some_and(|h| unsafe { GetForegroundWindow() } == h);
    let capture = active && focused;
    // El primer retrazado capturado solo centra el cursor.
    let fresh = capture && !s.captured;
    if capture != s.captured {
        w.set_cursor_visibility(!capture);
        s.captured = capture;
    }
    let (mut dx, mut dy, mut bits) = (0i64, 0i64, 0u8);
    if capture {
        let h = hwnd.unwrap();
        let mut r = [0; 4];
        let mut c: [i32; 2];
        let mut p = [0; 2];
        unsafe {
            GetClientRect(h, &mut r);
            c = [(r[2] - r[0]) / 2, (r[3] - r[1]) / 2];
            ClientToScreen(h, &mut c);
            GetCursorPos(&mut p);
            SetCursorPos(c[0], c[1]);
        }
        if !fresh {
            dx = (p[0] - c[0]) as i64;
            dy = (p[1] - c[1]) as i64;
        }
        let down = |k: i32| unsafe { GetAsyncKeyState(k) } as u16 & 0x8000 != 0;
        bits |= down(0x01) as u8 | (down(0x02) as u8) << 1;
        for (i, k) in [Key::W, Key::A, Key::S, Key::D].into_iter().enumerate() {
            bits |= (w.is_key_down(k) as u8) << (2 + i);
        }
        if let Some((_, y)) = w.get_scroll_wheel() {
            if y != 0.0 {
                s.wheel = 6;
            }
        }
    }
    for &(f, d, sx, sy, b) in &s.script {
        if frame >= f && frame < f + d {
            dx += sx as i64;
            dy += sy as i64;
            bits |= b;
        }
    }
    let k = UNITS_PER_COUNT * s.sens;
    let dy = if s.invert { -dy } else { dy };
    let mouse = Mouse { on: s.want, dx: (dx as f64 * k).round() as i32, dy: (dy as f64 * k).round() as i32 };
    if !active {
        return (0, mouse);
    }
    // Los botones del mando que el esquema de control usa para cada cosa.
    let (act, dig) = unsafe {
        if s.level == 1 {
            (&level__g_CtlActMask[player], &level__g_CtlDigital[player])
        } else {
            (&level2p__g_CtlActMask[player], &level2p__g_CtlDigital[player])
        }
    };
    let mut b = 0u32;
    let mut on = |cond: bool, mask: u32| {
        if cond {
            b |= mask;
        }
    };
    let key = |k: Key| focused && w.is_key_down(k);
    on(bits & 4 != 0, dig[AXIS_WALK].btn_neg);
    on(bits & 16 != 0, dig[AXIS_WALK].btn_pos);
    on(bits & 8 != 0, dig[AXIS_STRAFE].btn_neg);
    on(bits & 32 != 0, dig[AXIS_STRAFE].btn_pos);
    on(bits & 1 != 0, act[CTL_FIRE]);
    on(bits & 2 != 0, act[CTL_AIM]);
    on(key(Key::Space), act[CTL_JUMP]);
    on(key(Key::C) || key(Key::LeftCtrl), act[CTL_CROUCH]);
    on(key(Key::E) || key(Key::R), act[CTL_ACTION]);
    on(key(Key::Q) || s.wheel > 2, act[CTL_HOLSTER]);
    on(key(Key::Escape), act[CTL_PAUSE]);
    s.wheel = s.wheel.saturating_sub(1);
    // Las máscaras del juego (include/pad.h) llevan los dos bytes del mando al revés que los botones en bruto.
    ((b as u16).swap_bytes(), mouse)
}

/// El ratón de cada jugador en este retrazado, ya pasado por la red y la grabación: lo que verá el juego.
pub fn apply(mice: [Mouse; 2]) {
    let s = state();
    for (p, m) in mice.into_iter().enumerate() {
        s.on[p] = m.on;
        let drop = |s: &mut State| {
            s.used[p] = (s.used[p].0 + s.acc[p].0 as i64, s.used[p].1 + s.acc[p].1 as i64);
            s.acc[p] = (0, 0);
        };
        if !m.on {
            drop(s);
            continue;
        }
        s.age[p] += 1;
        if s.age[p] > STALE {
            drop(s);
        }
        s.acc[p] = (s.acc[p].0.saturating_add(m.dx), s.acc[p].1.saturating_add(m.dy));
        s.moved[p] = (s.moved[p].0 + m.dx as i64, s.moved[p].1 + m.dy as i64);
    }
}

/// Desde el C (src/level/port_mouse.h): lo que se ha movido el ratón desde la última vez, si el modo está puesto
/// para el mando `pad` (0 el jugador 1, 1 el 2).
#[no_mangle]
pub unsafe extern "C" fn port_mouse_look(pad: i32, dx: *mut i32, dy: *mut i32) -> i32 {
    let s = state();
    let p = pad as usize;
    if p > 1 || !s.on[p] {
        return 0;
    }
    *dx = s.acc[p].0;
    *dy = s.acc[p].1;
    s.used[p] = (s.used[p].0 + s.acc[p].0 as i64, s.used[p].1 + s.acc[p].1 as i64);
    s.acc[p] = (0, 0);
    s.age[p] = 0;
    s.asked = p;
    1
}

/// Desde el C (src/level/port_mouse.h), después de girar la vista con el ratón: por cuánto se dividió (apuntando,
/// 2; con la mira telescópica, 6) y el cabeceo con que quedó.
#[no_mangle]
pub extern "C" fn port_mouse_seen(div: i32, pitch: i32) {
    let s = state();
    s.div[s.asked] = div.max(1);
    s.pitch[s.asked] = pitch;
}

/// Lo que el juego ha gastado del ratón del jugador de este PC hasta ahora (para apuntarlo con cada fotograma:
/// interp.rs).
pub fn used() -> (i64, i64) {
    let s = state();
    s.used[s.local]
}

/// La mira inmediata (interp.rs): el giro (en unidades de ángulo del juego: rumbo y cabeceo) que le falta a un
/// fotograma pintado cuando el juego había gastado `used` del ratón, con todo lo que se ha movido desde entonces (0 si
/// nada: entonces el giro es el del fotograma, que ya va por delante de los intermedios).
/// Solo en las misiones (LEVEL) y con el modo ratón; el juego no se entera. `MOH_MOUSE_AHEAD=0` lo quita.
pub fn ahead(used: (i64, i64)) -> Option<(f32, f32)> {
    static OFF: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    if *OFF.get_or_init(|| std::env::var("MOH_MOUSE_AHEAD").is_ok_and(|v| v == "0")) {
        return None;
    }
    let s = state();
    // Y solo si el juego está leyendo el ratón (cada fotograma, dos retrazados): no en la pausa ni mientras la
    // cámara no es la del jugador, que lo tira sin girar.
    let p = s.local;
    if s.level != 1 || !s.on[p] || !s.want || s.age[p] > 2 {
        return None;
    }
    let (dx, dy) = (s.moved[p].0 - used.0, s.moved[p].1 - used.1);
    let (div, old) = (s.div[p] as i64, s.pitch[p] as i64);
    const LIM: i64 = 0x02AA_0000;
    let pitch = (old - dy / div).clamp(-LIM, LIM);
    Some(((dx / div) as f32, (pitch - old) as f32))
}
