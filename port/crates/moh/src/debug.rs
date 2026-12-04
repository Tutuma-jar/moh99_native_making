//! Ganchos para probar sin jugar: `MOH_DEBUG=kill@1700,win@2500` mata al jugador o gana el nivel en ese retrazado
//! (contado desde el arranque, como MOH_SCREENSHOT). Solo actúan con LEVEL o LEVEL2P cargado.
//!
//! - `kill`: lo que hace el juego cuando el jugador cae demasiado (`Obj_Hurt` con 10 000 de daño).
//! - `win`: da por cumplidos los objetivos y hace lo que la entidad de fin de nivel (`LVL_WON | LVL_QUIT` en `g_LevelFlags`).
//! - `god`: el truco de invencible (`CHEAT_INVINCIBLE` en las opciones del nivel).
//! - `enemies`: apunta en moh.log los soldados y perros vivos, con su distancia al jugador.
//! - `objs`: cuántos objetos hay de cada tipo.
//! - `spawn`: crea los enemigos de las tres entidades de enemigo más cercanas, como lo haría su guion.
//! - `tp`: lleva al jugador a 800 unidades del soldado vivo más cercano o, si no hay, de la entidad de enemigo más
//!   cercana (para ver combate sin recorrer el mapa).
//! - `aim`: gira la mirada del jugador hacia el soldado vivo más cercano.
//!
//! `MOH_AUTOWIN=N` gana cada nivel N retrazados después de cargarlo (para recorrer una misión entera).
//! `MOH_LEVEL=2.1` hace que LEVEL cargue la misión 2, nivel 1 (los dos desde 1) en vez del que eligió la shell; la
//! shell sigue con su progreso (al acabar, pasa al nivel siguiente del que ella eligió).

use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::OnceLock;

#[repr(C)]
pub struct Obj {
    _opaque: [u8; 0],
}

extern "C" {
    static mut g_GameOpts: [u8; 0];
    static mut level__g_pPlayerObj: *mut Obj;
    static mut level__g_LevelFlags: i32;
    static mut level__g_ObjectiveCount: i32;
    static mut level__g_ObjectiveDone: [i32; 0];
    fn level__Obj_Hurt(obj: *mut Obj, damage: i32, other: *mut Obj, unused: i32);
    static mut level2p__g_pPlayerObj: *mut Obj;
    static mut level2p__g_LevelFlags: i32;
    fn level2p__Obj_Hurt(obj: *mut Obj, damage: i32, other: *mut Obj, unused: i32);
    static mut level__g_pObjectList: *mut Obj;
    static mut level__g_pSceneObj: *mut Obj;
    fn level__Entity_SpawnOnce(ent: *mut u8, unused: i32);
}

/// Desplazamiento de `cheatsOn` en GameOpts (src/level/level.h).
const CHEATS_ON: usize = 0xD8;
const CHEAT_INVINCIBLE: u32 = 0x80;
const LVL_WON_QUIT: i32 = 0x24;
// Obj (src/level/level.h).
const OBJ_NEXT: usize = 0x4;
const OBJ_TYPE: usize = 0x8;
const OBJ_FLAGS: usize = 0xC;
const OBJ_HEALTH: usize = 0xF4;
const OBJ_POS: usize = 0x20C;
const OBJ_ROT: usize = 0x228;
const TYPE_SOLDIER: u32 = 0x1402;
const TYPE_DOG: u32 = 0x1405;
const OBJ_DEAD: u32 = 0x2000_0000;

unsafe fn rd(o: *mut Obj, off: usize) -> u32 {
    ((o as *mut u8).add(off) as *const u32).read()
}

unsafe fn pos(o: *mut Obj) -> [i32; 3] {
    let p = (o as *mut u8).add(OBJ_POS) as *const i32;
    [p.read(), p.add(1).read(), p.add(2).read()]
}

const OBJ_CTL: usize = 0x388;

/// Posiciones (en unidades del mundo) de las entidades de enemigo (clase 3) de la escena, de la más cercana al jugador
/// a la más lejana.
unsafe fn enemy_entities() -> Vec<([i32; 3], *mut u8)> {
    let me = pos(level__g_pPlayerObj);
    let ctl = rd(level__g_pSceneObj, OBJ_CTL) as *mut u8;
    let n = (ctl.add(0x10) as *const i32).read();
    let list = (ctl.add(0x14) as *const *mut u32).read();
    let mut out: Vec<([i32; 3], *mut u8, i64)> = Vec::new();
    for i in 0..n as usize {
        let def = list.add(i * 2 + 1).read() as *const u8;
        if (def.add(0xC) as *const i32).read() != 3 {
            continue;
        }
        let p = def.add(0x10) as *const i16;
        let e = [p.read() as i32, p.add(1).read() as i32, p.add(2).read() as i32];
        let d: f64 = (0..3).map(|k| ((e[k] - (me[k] >> 16)) as f64).powi(2)).sum();
        out.push((e, list.add(i * 2) as *mut u8, d.sqrt() as i64));
    }
    out.sort_by_key(|e| e.2);
    out.into_iter().map(|e| (e.0, e.1)).collect()
}

/// Los enemigos vivos de LEVEL y su distancia al jugador (en unidades del mundo), del más cercano al más lejano.
unsafe fn enemies() -> Vec<(*mut Obj, u32, i64)> {
    let me = pos(level__g_pPlayerObj);
    let mut out = Vec::new();
    let mut o = level__g_pObjectList;
    while !o.is_null() {
        let t = rd(o, OBJ_TYPE);
        if (t == TYPE_SOLDIER || t == TYPE_DOG) && rd(o, OBJ_FLAGS) & OBJ_DEAD == 0 {
            let p = pos(o);
            let d: f64 = (0..3).map(|i| (((p[i] - me[i]) >> 16) as f64).powi(2)).sum();
            out.push((o, t, d.sqrt() as i64));
        }
        o = rd(o, OBJ_NEXT) as *mut Obj;
    }
    out.sort_by_key(|e| e.2);
    out
}

fn actions() -> &'static [(String, u32)] {
    static A: OnceLock<Vec<(String, u32)>> = OnceLock::new();
    A.get_or_init(|| {
        let Ok(v) = std::env::var("MOH_DEBUG") else { return Vec::new() };
        v.split(',')
            .filter_map(|it| {
                let (what, at) = it.trim().split_once('@')?;
                Some((what.to_string(), at.parse().ok()?))
            })
            .collect()
    })
}

/// Desplazamientos de `mission` y `level` en GameOpts.
const OPT_MISSION: usize = 0x94;
const OPT_LEVEL: usize = 0x98;

/// Al cargar un overlay: con MOH_LEVEL, el nivel que cargará LEVEL.
pub fn on_overlay(file: &str) {
    let level = file == "LEVEL.BIN" || file == "LEVEL2P.BIN";
    LOADED_AT.store(if level { u32::MAX } else { 0 }, Ordering::Relaxed);
    let Ok(v) = std::env::var("MOH_LEVEL") else { return };
    if file != "LEVEL.BIN" {
        return;
    }
    let Some((m, l)) = v.split_once('.').and_then(|(m, l)| Some((m.parse::<i32>().ok()?, l.parse::<i32>().ok()?)))
    else {
        crate::log!("MOH_LEVEL: no entiendo «{v}» (misión.nivel, desde 1)");
        return;
    };
    crate::log!("MOH_LEVEL: misión {m}, nivel {l}");
    unsafe {
        let o = std::ptr::addr_of_mut!(g_GameOpts) as *mut u8;
        *(o.add(OPT_MISSION) as *mut i32) = m - 1;
        *(o.add(OPT_LEVEL) as *mut i32) = l - 1;
    }
}

/// En cada retrazado.
pub fn tick(frame: u32) {
    for (what, at) in actions() {
        if *at == frame {
            run(what, frame);
        }
    }
    // MOH_AUTOWIN=N: gana cada nivel N retrazados después de cargarlo.
    let loaded = LOADED_AT.load(Ordering::Relaxed);
    if loaded == u32::MAX {
        LOADED_AT.store(frame, Ordering::Relaxed);
    } else if loaded != 0 && autowin().is_some_and(|n| frame == loaded + n) {
        run("win", frame);
    }
}

/// Retrazado en que se cargó el último LEVEL o LEVEL2P (u32::MAX: se acaba de cargar; 0: ninguno).
static LOADED_AT: AtomicU32 = AtomicU32::new(0);

fn autowin() -> Option<u32> {
    static N: OnceLock<Option<u32>> = OnceLock::new();
    *N.get_or_init(|| std::env::var("MOH_AUTOWIN").ok()?.parse().ok())
}

fn run(what: &str, frame: u32) {
    {
        let ov = crate::overlay::current();
        crate::log!("MOH_DEBUG: {what} en el retrazado {frame} ({ov})");
        unsafe {
            match (what, ov) {
                ("kill", "LEVEL.BIN") => level__Obj_Hurt(level__g_pPlayerObj, 0x2710_0000, std::ptr::null_mut(), -1),
                ("kill", "LEVEL2P.BIN") => {
                    level2p__Obj_Hurt(level2p__g_pPlayerObj, 0x2710_0000, std::ptr::null_mut(), -1)
                }
                ("win", "LEVEL.BIN") => {
                    // Con todos los objetivos cumplidos, para que la shell lo dé por superado.
                    let done = std::ptr::addr_of_mut!(level__g_ObjectiveDone) as *mut i32;
                    for i in 0..level__g_ObjectiveCount.max(0) as usize {
                        *done.add(i) = 1;
                    }
                    level__g_LevelFlags |= LVL_WON_QUIT;
                }
                ("win", "LEVEL2P.BIN") => level2p__g_LevelFlags |= LVL_WON_QUIT,
                ("god", "LEVEL.BIN") => {
                    let p = (std::ptr::addr_of_mut!(g_GameOpts) as *mut u8).add(CHEATS_ON) as *mut u32;
                    *p |= CHEAT_INVINCIBLE;
                }
                ("enemies", "LEVEL.BIN") => {
                    crate::log!("  jugador: salud {:#x}", rd(level__g_pPlayerObj, OBJ_HEALTH));
                    for (o, t, d) in enemies() {
                        let p = pos(o);
                        crate::log!(
                            "  {} a {d}: ({}, {}, {}), salud {:#x}",
                            if t == TYPE_SOLDIER { "soldado" } else { "perro" },
                            p[0] >> 16,
                            p[1] >> 16,
                            p[2] >> 16,
                            rd(o, OBJ_HEALTH)
                        );
                    }
                }
                ("objs", "LEVEL.BIN") => {
                    let mut counts = std::collections::BTreeMap::new();
                    let mut o = level__g_pObjectList;
                    while !o.is_null() {
                        *counts.entry(rd(o, OBJ_TYPE)).or_insert(0) += 1;
                        o = rd(o, OBJ_NEXT) as *mut Obj;
                    }
                    crate::log!("  tipos: {:x?}", counts);
                }
                ("spawn", "LEVEL.BIN") => {
                    for (p, ent) in enemy_entities().into_iter().take(3) {
                        crate::log!("  enemigo de la entidad en ({}, {}, {})", p[0], p[1], p[2]);
                        level__Entity_SpawnOnce(ent, 0);
                    }
                }
                ("tp", "LEVEL.BIN") => {
                    // Al soldado vivo más cercano o, si no hay ninguno creado, a la entidad de enemigo más cercana.
                    let target = match enemies().iter().find(|e| e.1 == TYPE_SOLDIER) {
                        Some(&(o, _, _)) => Some(pos(o).map(|v| v >> 16)),
                        None => enemy_entities().first().map(|e| e.0),
                    };
                    if let Some(p) = target {
                        crate::log!("  al enemigo de ({}, {}, {})", p[0], p[1], p[2]);
                        let dst = (level__g_pPlayerObj as *mut u8).add(OBJ_POS) as *mut i32;
                        *dst = (p[0] - 800) << 16;
                        *dst.add(1) = p[1] << 16;
                        *dst.add(2) = p[2] << 16;
                    }
                }
                ("aim", "LEVEL.BIN") => {
                    // Gira la mirada del jugador hacia el soldado vivo más cercano (PlayerCtl.yaw, 0x184, y Obj.rot.y).
                    if let Some(&(o, _, _)) = enemies().iter().find(|e| e.1 == TYPE_SOLDIER) {
                        let (t, me) = (pos(o), pos(level__g_pPlayerObj));
                        let (dx, dz) = ((t[0] - me[0]) as f64, (t[2] - me[2]) as f64);
                        let yaw = (dx.atan2(dz) * 2048.0 / std::f64::consts::PI) as i32;
                        crate::log!("  guiñada {yaw:#x}");
                        let ctl = rd(level__g_pPlayerObj, OBJ_CTL) as *mut u8;
                        *(ctl.add(0x184) as *mut i32) = yaw << 16;
                        *((level__g_pPlayerObj as *mut u8).add(OBJ_ROT + 4) as *mut i32) = yaw << 16;
                    }
                }
                _ => crate::log!("MOH_DEBUG: «{what}» no se puede ahora"),
            }
        }
    }
}
