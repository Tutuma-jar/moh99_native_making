//! libpad: el mando, desde el teclado.
//!
//! En la consola, `PadInitDirect(buf1, buf2)` daba dos búferes que la interrupción de cada retrazado rellenaba con lo
//! que respondía cada puerto: `buf[0]` 0 si hay mando (0xFF si no), `buf[1]` el tipo y la longitud (0x41: digital,
//! dos bytes), y `buf[2..4]` los botones, a 0 los pulsados. Aquí `update` hace lo mismo en cada `VSync` con el estado
//! del teclado y de los mandos de Windows (`video`). Los dos puertos dan mandos digitales; el 2 solo está conectado
//! cuando hay con qué manejarlo (un segundo mando de Windows, sus teclas, `MOH_PAD2` o MOH_INPUT con botones `2…`).

use std::ptr::null_mut;

static mut BUF: [*mut u8; 2] = [null_mut(), null_mut()];
static mut RUNNING: bool = false;
static mut PAD2: bool = false;

/// Bits de los botones, como los da el mando (a 1 aquí; en el búfer van negados).
pub mod btn {
    pub const SELECT: u16 = 1 << 0;
    pub const START: u16 = 1 << 3;
    pub const UP: u16 = 1 << 4;
    pub const RIGHT: u16 = 1 << 5;
    pub const DOWN: u16 = 1 << 6;
    pub const LEFT: u16 = 1 << 7;
    pub const L2: u16 = 1 << 8;
    pub const R2: u16 = 1 << 9;
    pub const L1: u16 = 1 << 10;
    pub const R1: u16 = 1 << 11;
    pub const TRIANGLE: u16 = 1 << 12;
    pub const CIRCLE: u16 = 1 << 13;
    pub const CROSS: u16 = 1 << 14;
    pub const SQUARE: u16 = 1 << 15;
}

/// Lo llama `VSync` tras leer el teclado: los botones de cada puerto (None, sin mando).
pub fn update(p1: u16, p2: Option<u16>) {
    unsafe {
        PAD2 = p2.is_some();
        if !RUNNING {
            return;
        }
        for (i, buttons) in [Some(p1), p2].into_iter().enumerate() {
            let Some(b) = BUF[i].as_mut() else { continue };
            let b = b as *mut u8;
            let Some(buttons) = buttons else {
                *b = 0xFF;
                continue;
            };
            *b = 0;
            *b.add(1) = 0x41;
            *b.add(2) = !(buttons as u8);
            *b.add(3) = !((buttons >> 8) as u8);
            for i in 4..8 {
                *b.add(i) = 0x80; // sticks en el centro, por si alguien los mira
            }
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn PadInitDirect(a: *mut u8, b: *mut u8) {
    BUF = [a, b];
    for p in BUF {
        if !p.is_null() {
            *p = 0xFF;
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn PadStartCom() {
    RUNNING = true;
}

#[no_mangle]
pub unsafe extern "C" fn PadStopCom() {
    RUNNING = false;
}

/// 0: no hay mando; 2: mando estable sin modos que consultar (digital).
#[no_mangle]
pub extern "C" fn PadGetState(port: i32) -> i32 {
    match port {
        0 => 2,
        0x10 if unsafe { PAD2 } => 2,
        _ => 0,
    }
}

/// Información de modos del mando: un digital no tiene.
#[no_mangle]
pub extern "C" fn PadInfoMode(_port: i32, _term: i32, _offs: i32) -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn PadSetMainMode(_port: i32, _offs: i32, _lock: i32) -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn PadSetAct(_port: i32, _data: *const u8, _len: i32) {}

#[no_mangle]
pub extern "C" fn PadSetActAlign(_port: i32, _data: *const u8) -> i32 {
    1
}
