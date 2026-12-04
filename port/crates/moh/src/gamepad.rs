//! Mandos de Windows (XInput): el primero va al puerto 1 y el segundo al puerto 2, como mandos digitales (el stick
//! izquierdo hace de cruceta).
//!
//! Botones: A ✕, B ○, X □, Y △, LB/RB L1/R1, gatillos L2/R2, Start y Back (Select).

use crate::psx::pad::btn;

#[repr(C)]
#[derive(Default)]
struct Gamepad {
    buttons: u16,
    left_trigger: u8,
    right_trigger: u8,
    lx: i16,
    ly: i16,
    rx: i16,
    ry: i16,
}

#[repr(C)]
#[derive(Default)]
struct State {
    packet: u32,
    pad: Gamepad,
}

#[link(name = "xinput")]
extern "system" {
    fn XInputGetState(index: u32, state: *mut State) -> u32;
}

const MAP: [(u16, u16); 12] = [
    (0x0001, btn::UP),
    (0x0002, btn::DOWN),
    (0x0004, btn::LEFT),
    (0x0008, btn::RIGHT),
    (0x0010, btn::START),
    (0x0020, btn::SELECT),
    (0x0100, btn::L1),
    (0x0200, btn::R1),
    (0x1000, btn::CROSS),
    (0x2000, btn::CIRCLE),
    (0x4000, btn::SQUARE),
    (0x8000, btn::TRIANGLE),
];

/// Zona muerta del stick y umbral de los gatillos (los de XInput por defecto).
const DEAD: i16 = 7849;
const TRIGGER: u8 = 30;

/// Los botones del mando `i` (0 a 3), o None si no está conectado.
pub fn read(i: u32) -> Option<u16> {
    let mut s = State::default();
    if unsafe { XInputGetState(i, &mut s) } != 0 {
        return None;
    }
    let g = &s.pad;
    let mut b = 0;
    for (x, p) in MAP {
        if g.buttons & x != 0 {
            b |= p;
        }
    }
    if g.left_trigger > TRIGGER {
        b |= btn::L2;
    }
    if g.right_trigger > TRIGGER {
        b |= btn::R2;
    }
    if g.lx < -DEAD {
        b |= btn::LEFT;
    }
    if g.lx > DEAD {
        b |= btn::RIGHT;
    }
    if g.ly > DEAD {
        b |= btn::UP;
    }
    if g.ly < -DEAD {
        b |= btn::DOWN;
    }
    Some(b)
}
