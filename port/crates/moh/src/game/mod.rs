//! Código del juego que ya vive en Rust.
//!
//! Primero, lo que en el SLUS era asm escrito a mano (src/main/game_80010000.c, comp_draw.h y skin_asm.h: transliterado a
//! C con registros de MIPS, que en x86 no compila): el dibujo de los compartimentos, las mallas con esqueleto y el empalme
//! de tablas de ordenación. Cada rutina está dos veces en el SLUS, para LEVEL y para LEVEL2P (`…2P`), y solo cambian los
//! datos del overlay que leen: aquí es una sola función con los datos como parámetro (`Ovl`).
//!
//! Después, las unidades del C de src/ que se van reescribiendo (port/replaced.txt): `level.rs` es lo que usan del
//! resto de LEVEL y LEVEL2P, y graft.rs las pone en lugar de las funciones C.

pub mod comp;
pub mod delayed_sound;
pub mod level;
pub mod ot;
pub mod skin;

/// Los datos de un overlay que leen las rutinas del SLUS.
pub struct Ovl {
    pub skin_num_joints: *const i32,
    pub skin_num_lists: *const i32,
    pub p_skin_scratch: *mut *mut u8,
}

extern "C" {
    static level__g_SkinNumJoints: i32;
    static level__g_SkinNumLists: i32;
    static mut level__g_pSkinScratch: *mut u8;
    static level2p__g_SkinNumJoints: i32;
    static level2p__g_SkinNumLists: i32;
    static mut level2p__g_pSkinScratch: *mut u8;
}

pub fn level() -> Ovl {
    Ovl {
        skin_num_joints: &raw const level__g_SkinNumJoints,
        skin_num_lists: &raw const level__g_SkinNumLists,
        p_skin_scratch: &raw mut level__g_pSkinScratch,
    }
}

pub fn level2p() -> Ovl {
    Ovl {
        skin_num_joints: &raw const level2p__g_SkinNumJoints,
        skin_num_lists: &raw const level2p__g_SkinNumLists,
        p_skin_scratch: &raw mut level2p__g_pSkinScratch,
    }
}

/// El scratchpad (src/level/level.h, SCRATCHPAD()).
pub fn scratchpad() -> *mut u8 {
    (&raw mut crate::overlay::g_PortScratchpad).cast()
}
