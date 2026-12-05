//! Sonido con retardo (src/level/delayed_sound.c): tras un disparo, el casquillo suena un poco después.
//!
//! La primera unidad del C reescrita en Rust con el arnés de la fase 4: graft.rs la injerta sobre las funciones C, y
//! `MOH_C=all` con una grabación comprueba que hace lo mismo que ellas (README: «Comparar C y Rust»).

use super::level::obj::{self, field};
use super::level::{api, psx_rand, Obj, Vec3};
use std::ptr::null_mut;

/// Tipo de objeto (`TYPE_DELAYED_SOUND`).
const TYPE_DELAYED_SOUND: u32 = 0x66;
/// Banco 0: el casquillo (este o el siguiente, al azar).
const SND0_CASING_A: i32 = 0x10;
/// Como mucho, tantos a la vez.
const MAX: u32 = 5;

/// `DelayedSoundCtl` (0xC bytes): fotogramas que faltan, handle del que dispara (nadie lo lee) y tono (16.16).
#[repr(C)]
struct Ctl {
    delay: i32,
    h_owner: i32,
    pitch: i32,
}

/// `DelayedSound_Update`, el onUpdate: cuenta atrás; al llegar a 0 suena, se descuenta y se borra el objeto.
pub unsafe extern "C" fn update<const L2P: bool>(o: *mut Obj) {
    let lv = api::<L2P>();
    let ctl = *field::<*mut Ctl>(o, obj::CTL);
    (*ctl).delay = (*ctl).delay.wrapping_sub(1);
    if (*ctl).delay == 0 {
        let snd = (psx_rand() & 1) | SND0_CASING_A;
        (lv.Sound_Play)(0, snd, o, 0xCCCC, 0, (*ctl).pitch, 0x199B, 0, 0, 0, 0);
        *lv.g_NumDelayedSounds = (*lv.g_NumDelayedSounds).wrapping_sub(1);
        (lv.Obj_Delete)(o);
    }
}

/// `DelayedSound_Create(dueño, posición, tono)`: un objeto sin modelo que suena al cabo de 8 a 23 fotogramas.
pub unsafe extern "C" fn create<const L2P: bool>(owner: *mut Obj, pos: *const Vec3, pitch: i32) -> *mut Obj {
    let lv = api::<L2P>();
    if *lv.g_NumDelayedSounds as u32 >= MAX {
        return null_mut();
    }
    let o = (lv.Obj_Create)(obj::CREATE_RENDER, size_of::<Ctl>() as i32, -1, 0, 0, 0, 0, null_mut());
    if o.is_null() {
        return null_mut();
    }
    *field(o, obj::TYPE) = TYPE_DELAYED_SOUND;
    *field(o, obj::FLAGS) = obj::OBJ_FROZEN | obj::OBJ_CULL_DRAW | obj::OBJ_CULL_POSE | 0x400_0000;
    *field(o, obj::FLAGS2) = obj::OBJ2_NO_WALLS | obj::OBJ2_NO_TOUCH | obj::OBJ2_NO_FLOOR | obj::OBJ2_NO_AIM;
    // El onUpdate es la función C (el juego guarda su dirección): su entrada salta a `update` si está injertada.
    *field(o, obj::ON_UPDATE) = lv.DelayedSound_Update as usize;
    for f in [obj::ON_DAMAGE, obj::ON_DRAW, obj::ON_COLLIDE, obj::ON_TOUCH] {
        *field::<usize>(o, f) = 0;
    }
    *field(o, obj::ON_DELETE) = lv.SimpleObjectDeleteHandler as usize;
    *field::<i32>(o, obj::COLLIDE_MASK) = 0;
    *field::<Vec3>(o, obj::POS) = *pos;
    let ctl = *field::<*mut Ctl>(o, obj::CTL);
    (*ctl).delay = (psx_rand() & 0xF) + 8;
    (lv.Handle_Set)(&raw mut (*ctl).h_owner, owner);
    (*ctl).pitch = pitch;
    *lv.g_NumDelayedSounds = (*lv.g_NumDelayedSounds).wrapping_add(1);
    (lv.ObjList_InsertAfterCamera)(o);
    o
}
