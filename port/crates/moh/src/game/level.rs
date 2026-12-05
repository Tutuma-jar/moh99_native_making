//! LEVEL y LEVEL2P vistos desde Rust: lo que las unidades reescritas usan del resto del C (funciones y datos) y los
//! desplazamientos de sus estructuras (src/level/level.h).
//!
//! LEVEL2P compila los mismos fuentes que LEVEL (sus `.c` incluyen los de src/level), así que cada reescritura sirve
//! para los dos: es genérica en `L2P` y saca de `api::<L2P>()` las funciones y los datos de su overlay.

use std::ffi::c_void;

/// Un objeto del juego (`Obj`, 0x3A0 bytes): se maneja por desplazamientos (`obj`).
#[repr(C)]
pub struct Obj {
    _opaque: [u8; 0],
}

/// `Vec3` (src/level/level.h): x, y, z en 16.16.
pub type Vec3 = [i32; 3];

/// Declara, para cada overlay, las funciones y datos del C que usa Rust, y arma con ellos un `Level`.
macro_rules! level_api {
    (
        fns { $( $f:ident ( $($a:ty),* ) $(-> $r:ty)? ; )* }
        data { $( $d:ident : $t:ty ; )* }
    ) => {
        /// Las funciones y datos del C de un overlay.
        #[allow(non_snake_case, dead_code)]
        pub struct Level {
            $( pub $f: unsafe extern "C" fn($($a),*) $(-> $r)?, )*
            $( pub $d: *mut $t, )*
        }

        macro_rules! ext {
            ($m:ident, $p:literal) => {
                pub mod $m {
                    #[allow(unused_imports)]
                    use super::*;
                    extern "C" {
                        $( #[link_name = concat!($p, stringify!($f))] pub fn $f($(_: $a),*) $(-> $r)?; )*
                        $( #[link_name = concat!($p, stringify!($d))] pub static mut $d: $t; )*
                    }
                    pub fn api() -> super::Level {
                        super::Level { $( $f, )* $( $d: &raw mut $d, )* }
                    }
                }
            };
        }
        ext!(l1, "level__");
        ext!(l2, "level2p__");
    };
}

level_api! {
    fns {
        Obj_Create(i32, i32, i32, i32, i32, i32, i32, *mut c_void) -> *mut Obj;
        Obj_Delete(*mut Obj);
        ObjList_InsertAfterCamera(*mut Obj);
        Handle_Set(*mut i32, *mut Obj) -> *mut Obj;
        Sound_Play(i16, i32, *mut Obj, i32, i32, i32, i32, u8, u8, i32, i32) -> i32;
        SimpleObjectDeleteHandler(*mut Obj);
        DelayedSound_Update(*mut Obj);
        DelayedSound_Create(*mut Obj, *const Vec3, i32) -> *mut Obj;
    }
    data {
        g_NumDelayedSounds: i32;
    }
}

/// Las funciones y los datos de LEVEL (`L2P` falso) o de LEVEL2P.
pub fn api<const L2P: bool>() -> Level {
    if L2P {
        l2::api()
    } else {
        l1::api()
    }
}

extern "C" {
    /// `rand` de la consola (port/crates/moh/c/libc.c).
    pub fn psx_rand() -> i32;
}

/// Campos de `Obj` (src/level/level.h).
pub mod obj {
    pub const TYPE: usize = 0x8;
    pub const FLAGS: usize = 0xC;
    pub const FLAGS2: usize = 0x10;
    pub const COLLIDE_MASK: usize = 0x14;
    pub const POS: usize = 0x20C;
    pub const ON_UPDATE: usize = 0x36C;
    pub const ON_DRAW: usize = 0x370;
    pub const ON_DAMAGE: usize = 0x374;
    pub const ON_COLLIDE: usize = 0x378;
    pub const ON_TOUCH: usize = 0x37C;
    pub const ON_DELETE: usize = 0x384;
    pub const CTL: usize = 0x388;

    pub const OBJ_FROZEN: u32 = 0x20000;
    pub const OBJ_CULL_DRAW: u32 = 0x100_0000;
    pub const OBJ_CULL_POSE: u32 = 0x200_0000;
    pub const OBJ2_NO_WALLS: u32 = 0x1;
    pub const OBJ2_NO_TOUCH: u32 = 0x2;
    pub const OBJ2_NO_FLOOR: u32 = 0x10;
    pub const OBJ2_NO_AIM: u32 = 0x200;
    /// `Obj_Create`: con RenderObj.
    pub const CREATE_RENDER: i32 = 0x1;

    /// Un campo de `o` (de tipo `T`) en el desplazamiento `off`.
    pub unsafe fn field<T>(o: *mut super::Obj, off: usize) -> *mut T {
        (o as *mut u8).add(off) as *mut T
    }
}
