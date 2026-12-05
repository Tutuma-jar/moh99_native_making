//! Grabar una partida, repetirla y comprobar que el juego hace exactamente lo mismo.
//!
//! Con el reloj del juego (clock.rs), lo único que cambia de una partida a otra es la entrada: los botones de cada
//! retrazado, la tarjeta de memoria con la que se empieza y los ganchos de depuración (`MOH_DEBUG`, `MOH_AUTOWIN`,
//! `MOH_LEVEL`). `MOH_RECORD=archivo` guarda todo eso y, en cada retrazado, la huella de la memoria del juego;
//! `MOH_REPLAY=archivo` lo vuelve a meter (sin teclado ni mandos, y con la tarjeta de la grabación solo en memoria) y
//! compara la huella retrazado a retrazado. Así se ve si un cambio en el motor o una reescritura en Rust cambia lo
//! que hace el juego, y en qué retrazado y en qué memoria empieza la diferencia.
//!
//! - Al acabar la grabación, el programa sale: código 0 si todas las huellas coinciden, 3 si alguna no (moh.log dice
//!   cuál fue la primera y en qué regiones). `MOH_REPLAY_CONTINUE=1` sigue jugando con el teclado. Con `MOH_FAST=1`
//!   va todo lo deprisa que pueda.
//! - En la primera huella distinta guarda la memoria de las regiones en `volcado_<retrazado>/` (junto a moh.log).
//!   `MOH_DUMP=n` guarda la del retrazado n de cualquier ejecución, para tener la otra mitad de la comparación
//!   (tools/diff_dumps.py dice qué símbolos cambian).
//! - `MOH_HASH=1` calcula la huella sin grabar (para medir lo que cuesta).
//!
//! La huella se toma al principio de cada retrazado (lo que el juego ha hecho desde el anterior) y por regiones: los
//! datos del SLUS, los de cada overlay, la RAM del juego (el montón), el scratchpad, la VRAM y la RAM de sonido.
//!
//! Las huellas solo se comparan si la grabación se hizo con este mismo ejecutable (la memoria guarda punteros, que
//! cambian con cualquier cambio en el código). Con otro, la partida se repite igual (la entrada es la misma y, si lo
//! que hace el juego no ha cambiado, hace lo mismo), pero sin comparar.
//!
//! Formato (todo en little endian): `MOHREP\0\0`, versión (u32), huella del ejecutable (u64), nombres de las regiones (u32 cuántas; cada una, u8
//! longitud y bytes), variables de entorno (u32 cuántas; cada una, u16 longitud y bytes de nombre y de valor), la
//! tarjeta (u32 longitud y bytes) y, por cada retrazado, los botones (u32: puerto 1 abajo, puerto 2 arriba), u8 de
//! banderas (bit 0: mando 2 conectado) y una huella u64 por región.

use std::io::{Read, Write};
use std::ptr::addr_of_mut;
use std::sync::OnceLock;

const MAGIC: &[u8; 8] = b"MOHREP\0\0";
const VERSION: u32 = 2;
/// Variables de entorno que cambian lo que hace el juego y viajan con la grabación.
const ENV: &[&str] = &["MOH_DEBUG", "MOH_AUTOWIN", "MOH_LEVEL", "MOH_WIDE"];

extern "C" {
    static mut port_ov_main_start: u8;
    static mut port_ov_main_end: u8;
    static mut port_ov_shell_start: u8;
    static mut port_ov_shell_end: u8;
    static mut port_ov_level_start: u8;
    static mut port_ov_level_end: u8;
    static mut port_ov_level2p_start: u8;
    static mut port_ov_level2p_end: u8;
}

/// Las regiones de memoria que forman el estado del juego.
fn regions() -> Vec<(&'static str, &'static [u8])> {
    unsafe fn between(a: *mut u8, b: *mut u8) -> &'static [u8] {
        std::slice::from_raw_parts(a, b as usize - a as usize)
    }
    unsafe {
        let vram = &*std::ptr::addr_of!(crate::video::VRAM);
        vec![
            ("main", between(addr_of_mut!(port_ov_main_start), addr_of_mut!(port_ov_main_end))),
            ("shell", between(addr_of_mut!(port_ov_shell_start), addr_of_mut!(port_ov_shell_end))),
            ("level", between(addr_of_mut!(port_ov_level_start), addr_of_mut!(port_ov_level_end))),
            ("level2p", between(addr_of_mut!(port_ov_level2p_start), addr_of_mut!(port_ov_level2p_end))),
            ("ram", crate::overlay::ram()),
            ("scratch", &*std::ptr::addr_of!(crate::overlay::g_PortScratchpad)),
            ("vram", std::slice::from_raw_parts(vram.as_ptr() as *const u8, vram.len() * 2)),
            ("spu", crate::psx::spu::ram()),
        ]
    }
}

/// Huella de 64 bits: cuatro carriles de multiplicar y rotar sobre palabras de 8 bytes (rápida; no criptográfica).
pub fn hash(data: &[u8]) -> u64 {
    const K: u64 = 0x9E37_79B9_7F4A_7C15;
    let mut lanes = [K, K ^ 1, K ^ 2, K ^ 3];
    let mut chunks = data.chunks_exact(32);
    for c in &mut chunks {
        for (i, lane) in lanes.iter_mut().enumerate() {
            let w = u64::from_le_bytes(c[i * 8..i * 8 + 8].try_into().unwrap());
            *lane = (*lane ^ w).wrapping_mul(K).rotate_left(29);
        }
    }
    let mut h = data.len() as u64;
    for (i, &b) in chunks.remainder().iter().enumerate() {
        h ^= (b as u64) << ((i % 8) * 8);
        if i % 8 == 7 {
            h = h.wrapping_mul(K).rotate_left(29);
        }
    }
    for lane in lanes {
        h = (h ^ lane).wrapping_mul(K).rotate_left(31);
    }
    h ^ (h >> 32)
}

/// Huella del propio ejecutable: las huellas de la memoria solo se pueden comparar con el mismo, porque la memoria
/// del juego guarda punteros (y valores sacados de ellos, como la comprobación de las cabeceras del montón), que
/// cambian en cuanto cambia el código.
fn exe_hash() -> u64 {
    std::env::current_exe().ok().and_then(|p| std::fs::read(p).ok()).map_or(0, |d| hash(&d))
}

struct Recording {
    /// Huella del ejecutable con que se grabó.
    exe: u64,
    regions: Vec<String>,
    env: Vec<(String, String)>,
    card: Vec<u8>,
    /// (botones, banderas, huellas) de cada retrazado.
    frames: Vec<(u32, u8, Vec<u64>)>,
}

fn rd<const N: usize>(r: &mut impl Read) -> std::io::Result<[u8; N]> {
    let mut b = [0u8; N];
    r.read_exact(&mut b)?;
    Ok(b)
}

fn rd_bytes(r: &mut impl Read, n: usize) -> std::io::Result<Vec<u8>> {
    let mut b = vec![0u8; n];
    r.read_exact(&mut b)?;
    Ok(b)
}

impl Recording {
    fn load(path: &str) -> std::io::Result<Recording> {
        let data = std::fs::read(path)?;
        let r = &mut &data[..];
        let bad = |what: &str| std::io::Error::new(std::io::ErrorKind::InvalidData, what.to_string());
        if &rd::<8>(r)? != MAGIC {
            return Err(bad("no es una grabación de moh"));
        }
        let v = u32::from_le_bytes(rd(r)?);
        if v == 0 || v > VERSION {
            return Err(bad(&format!("grabación de la versión {v} (esta lee hasta la {VERSION})")));
        }
        // La versión 1 no guardaba la huella del ejecutable: se repite sin comparar.
        let exe = if v >= 2 { u64::from_le_bytes(rd(r)?) } else { 0 };
        let mut regions = Vec::new();
        for _ in 0..u32::from_le_bytes(rd(r)?) {
            let n = rd::<1>(r)?[0] as usize;
            regions.push(String::from_utf8_lossy(&rd_bytes(r, n)?).into_owned());
        }
        let mut env = Vec::new();
        for _ in 0..u32::from_le_bytes(rd(r)?) {
            let mut s = || -> std::io::Result<String> {
                let n = u16::from_le_bytes(rd(r)?) as usize;
                Ok(String::from_utf8_lossy(&rd_bytes(r, n)?).into_owned())
            };
            let k = s()?;
            env.push((k, s()?));
        }
        let n = u32::from_le_bytes(rd(r)?) as usize;
        let card = rd_bytes(r, n)?;
        let mut frames = Vec::new();
        let size = 5 + 8 * regions.len();
        while r.len() >= size {
            let b = u32::from_le_bytes(rd(r)?);
            let f = rd::<1>(r)?[0];
            let h = (0..regions.len()).map(|_| rd(r).map(u64::from_le_bytes)).collect::<Result<_, _>>()?;
            frames.push((b, f, h));
        }
        Ok(Recording { exe, regions, env, card, frames })
    }
}

enum Mode {
    Off,
    /// Solo calcular la huella (MOH_HASH, o MOH_DUMP sin más).
    Hash,
    Record(std::fs::File),
    Replay(Replay),
}

struct Replay {
    rec: Recording,
    /// Para cada región de la grabación, su índice en `regions()` (None si este ejecutable no la tiene).
    map: Vec<Option<usize>>,
    first_diff: Option<u32>,
    diff_frames: u32,
    cont: bool,
    /// Grabada con este mismo ejecutable: solo entonces se comparan las huellas.
    same_exe: bool,
}

struct State {
    mode: Mode,
    /// Huellas tomadas al principio del retrazado en curso (se guardan con su entrada).
    hashes: Vec<u64>,
    tick: u32,
    dump_at: Option<u32>,
}

static mut STATE: Option<State> = None;

fn state() -> &'static mut State {
    unsafe { (*addr_of_mut!(STATE)).as_mut().expect("replay::init") }
}

static CARD: OnceLock<Option<Vec<u8>>> = OnceLock::new();

/// La tarjeta con la que empezó la grabación que se está repitiendo (None si no se repite ninguna).
pub fn card() -> Option<Vec<u8>> {
    CARD.get().cloned().flatten()
}

fn wr_str(out: &mut Vec<u8>, s: &str, wide: bool) {
    if wide {
        out.extend_from_slice(&(s.len() as u16).to_le_bytes());
    } else {
        out.push(s.len() as u8);
    }
    out.extend_from_slice(s.as_bytes());
}

/// Se llama al arrancar, antes que nada que lea las variables de entorno de `ENV`.
pub fn init() {
    let dump_at = std::env::var("MOH_DUMP").ok().and_then(|v| v.parse().ok());
    let mut mode = Mode::Off;
    let mut card = None;
    if let Ok(path) = std::env::var("MOH_REPLAY") {
        match Recording::load(&path) {
            Ok(rec) => {
                for (k, v) in &rec.env {
                    std::env::set_var(k, v);
                }
                for k in ENV {
                    if !rec.env.iter().any(|e| e.0 == *k) {
                        std::env::remove_var(k);
                    }
                }
                let names: Vec<&str> = regions().iter().map(|r| r.0).collect();
                let map = rec.regions.iter().map(|r| names.iter().position(|n| n == r)).collect();
                crate::log!(
                    "reproducción: {path}, {} retrazados ({:.1} s), entorno {:?}",
                    rec.frames.len(),
                    rec.frames.len() as f64 / 60.0,
                    rec.env
                );
                card = Some(rec.card.clone());
                let cont = std::env::var_os("MOH_REPLAY_CONTINUE").is_some();
                let same_exe = rec.exe == exe_hash();
                if !same_exe {
                    crate::log!("reproducción: grabada con otro ejecutable; se repite sin comparar huellas");
                }
                mode = Mode::Replay(Replay { rec, map, first_diff: None, diff_frames: 0, cont, same_exe });
            }
            Err(e) => {
                crate::log!("reproducción: no puedo leer {path}: {e}");
                std::process::exit(2);
            }
        }
    } else if let Ok(path) = std::env::var("MOH_RECORD") {
        let mut head = Vec::new();
        head.extend_from_slice(MAGIC);
        head.extend_from_slice(&VERSION.to_le_bytes());
        head.extend_from_slice(&exe_hash().to_le_bytes());
        let regs = regions();
        head.extend_from_slice(&(regs.len() as u32).to_le_bytes());
        for (name, _) in &regs {
            wr_str(&mut head, name, false);
        }
        let env: Vec<(&str, String)> = ENV.iter().filter_map(|k| Some((*k, std::env::var(k).ok()?))).collect();
        head.extend_from_slice(&(env.len() as u32).to_le_bytes());
        for (k, v) in &env {
            wr_str(&mut head, k, true);
            wr_str(&mut head, v, true);
        }
        let img = crate::psx::card::image();
        head.extend_from_slice(&(img.len() as u32).to_le_bytes());
        head.extend_from_slice(&img);
        match std::fs::File::create(&path).and_then(|mut f| f.write_all(&head).map(|_| f)) {
            Ok(f) => {
                crate::log!("grabando en {path} (entorno {env:?})");
                mode = Mode::Record(f);
            }
            Err(e) => crate::log!("grabación: no puedo crear {path}: {e}"),
        }
    } else if std::env::var_os("MOH_HASH").is_some() || dump_at.is_some() {
        mode = Mode::Hash;
    }
    let _ = CARD.set(card);
    unsafe { STATE = Some(State { mode, hashes: Vec::new(), tick: 0, dump_at }) };
}

/// Guarda la memoria de las regiones en `volcado_<n>/` (una por archivo, y `regiones.txt` con su dirección).
fn dump(n: u32) {
    let dir = crate::psx::log::dir().join(format!("volcado_{n}"));
    let _ = std::fs::create_dir_all(&dir);
    let mut index = String::new();
    for (name, mem) in regions() {
        let _ = std::fs::write(dir.join(format!("{name}.bin")), mem);
        index += &format!("{name} {:#010x} {:#x}\n", mem.as_ptr() as usize, mem.len());
    }
    let _ = std::fs::write(dir.join("regiones.txt"), index);
    crate::log!("volcado de la memoria del retrazado {n} en {}", dir.display());
}

/// Al principio de cada retrazado (`n`: los que ya han pasado): la huella de lo que el juego ha hecho desde el
/// anterior.
pub fn on_vsync(n: u32) {
    let s = state();
    s.tick = n;
    if s.dump_at == Some(n) {
        dump(n);
    }
    if matches!(s.mode, Mode::Off) {
        return;
    }
    s.hashes.clear();
    s.hashes.extend(regions().iter().map(|r| hash(r.1)));
    let Mode::Replay(r) = &mut s.mode else { return };
    if !r.same_exe {
        return;
    }
    let Some(want) = r.rec.frames.get(n as usize).map(|f| &f.2) else { return };
    let names: Vec<&str> = regions().iter().map(|r| r.0).collect();
    let diff: Vec<&str> = r
        .map
        .iter()
        .zip(want)
        .zip(&r.rec.regions)
        .filter(|((idx, w), _)| idx.is_some_and(|i| s.hashes[i] != **w))
        .map(|((idx, _), _)| names[idx.unwrap()])
        .collect();
    if diff.is_empty() {
        return;
    }
    r.diff_frames += 1;
    if r.first_diff.is_none() {
        r.first_diff = Some(n);
        crate::log!("reproducción: DIVERGENCIA en el retrazado {n}: {}", diff.join(", "));
        dump(n);
    }
}

/// Los botones de este retrazado (puerto 1 en los 16 bits bajos, puerto 2 en los altos, y si hay mando 2): los que
/// da el jugador, o los de la grabación si se está repitiendo una.
pub fn input(buttons: u32, pad2: bool) -> (u32, bool) {
    let s = state();
    let n = s.tick;
    match &mut s.mode {
        Mode::Off | Mode::Hash => (buttons, pad2),
        Mode::Record(f) => {
            let mut e = Vec::with_capacity(5 + 8 * s.hashes.len());
            e.extend_from_slice(&buttons.to_le_bytes());
            e.push(pad2 as u8);
            for h in &s.hashes {
                e.extend_from_slice(&h.to_le_bytes());
            }
            if let Err(err) = f.write_all(&e) {
                crate::log!("grabación: no se puede escribir: {err}");
                s.mode = Mode::Off;
            }
            (buttons, pad2)
        }
        Mode::Replay(r) => match r.rec.frames.get(n as usize) {
            Some(&(b, f, _)) => (b, f & 1 != 0),
            None => {
                let total = r.rec.frames.len();
                match r.first_diff {
                    None if !r.same_exe => crate::log!("reproducción: acabada, {total} retrazados (sin comparar)"),
                    None => crate::log!("reproducción: acabada, {total} retrazados, todas las huellas iguales"),
                    Some(d) => crate::log!(
                        "reproducción: acabada, {total} retrazados; {} con la huella distinta, el primero el {d}",
                        r.diff_frames
                    ),
                }
                let code = if r.first_diff.is_some() { 3 } else { 0 };
                if !r.cont {
                    std::process::exit(code);
                }
                s.mode = Mode::Off;
                (buttons, pad2)
            }
        },
    }
}

#[cfg(test)]
mod tests {
    use super::hash;

    #[test]
    fn huella() {
        let a = vec![7u8; 1000];
        let mut b = a.clone();
        assert_eq!(hash(&a), hash(&b));
        b[999] = 8;
        assert_ne!(hash(&a), hash(&b));
        b[999] = 7;
        b[3] = 0;
        assert_ne!(hash(&a), hash(&b));
        assert_ne!(hash(&a[..999]), hash(&a));
    }
}
