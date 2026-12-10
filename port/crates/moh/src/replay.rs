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
//! Las huellas solo se comparan si la grabación se hizo con el mismo juego, moh.exe (la memoria guarda punteros, que
//! cambian si cambia el C); el motor, moh_engine.dll, puede ser otro: así se ve si un cambio en Rust cambia lo que hace
//! el juego. Con otro moh.exe, la partida se repite igual (la entrada es la misma y, si lo que hace el juego no ha
//! cambiado, hace lo mismo), pero sin comparar, salvo con `MOH_REPLAY_COMPARE=1`.
//!
//! Formato (todo en little endian): `MOHREP\0\0`, versión (u32), huella del juego (u64, `exe_hash`), nombres de las regiones (u32 cuántas; cada una, u8
//! longitud y bytes), variables de entorno (u32 cuántas; cada una, u16 longitud y bytes de nombre y de valor), la
//! tarjeta (u32 longitud y bytes) y, por cada retrazado, los botones (u32: puerto 1 abajo, puerto 2 arriba), u8 de
//! banderas (bit 0: mando 2 conectado; bit 1: modo ratón del jugador 1, mouse.rs; bit 2: el del jugador 2), lo que se
//! ha movido el ratón (i32 x, i32 y; desde la versión 3, del jugador 1; desde la 4, también del 2, que en red, net.rs,
//! tiene el suyo) y una huella u64 por región. Desde la versión 5, con el bit 3 de las banderas, detrás de las huellas
//! van los 8 bytes de la configuración de la partida a dos que empieza en ese retrazado sin los menús (lobby.rs). La
//! versión 6 no cambia el formato: las anteriores se repiten sin el descarte exacto de los triángulos finos
//! (`exact_cull`); las de antes de la 7, sin alargar la pantalla de carga (`load_hold`).

use std::io::{Read, Write};
use std::ptr::addr_of_mut;
use std::sync::OnceLock;

use crate::mouse::Mouse;

const MAGIC: &[u8; 8] = b"MOHREP\0\0";
const VERSION: u32 = 7;
/// Variables de entorno que cambian lo que hace el juego y viajan con la grabación.
pub const ENV: &[&str] = &[
    "MOH_DEBUG",
    "MOH_AUTOWIN",
    "MOH_LEVEL",
    "MOH_WIDE",
    "MOH_FULLVIEW",
    "MOH_MATCH",
    "MOH_LOBBY",
    "MOH_CHEATS",
    "MOH_DRAWDIST",
    "MOH_NEARCLIP",
    "MOH_SKYSMOOTH",
    "MOH_VIEWMARGIN",
    "MOH_LOADHOLD",
];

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
pub fn regions() -> Vec<(&'static str, &'static [u8])> {
    unsafe fn between(a: *mut u8, b: *mut u8) -> &'static [u8] {
        std::slice::from_raw_parts(a, b as usize - a as usize)
    }
    unsafe {
        let vram = &*std::ptr::addr_of!(crate::video::VRAM);
        #[allow(unused_mut)]
        let mut v = vec![
            ("main", between(addr_of_mut!(port_ov_main_start), addr_of_mut!(port_ov_main_end))),
            ("shell", between(addr_of_mut!(port_ov_shell_start), addr_of_mut!(port_ov_shell_end))),
            ("level", between(addr_of_mut!(port_ov_level_start), addr_of_mut!(port_ov_level_end))),
            ("level2p", between(addr_of_mut!(port_ov_level2p_start), addr_of_mut!(port_ov_level2p_end))),
            ("ram", crate::overlay::ram()),
            ("scratch", &*std::ptr::addr_of!(crate::overlay::g_PortScratchpad)),
            ("vram", std::slice::from_raw_parts(vram.as_ptr() as *const u8, vram.len() * 2)),
            ("spu", crate::psx::spu::ram()),
        ];
        // La memoria baja de la PS1 que el juego toca por error (crash.rs).
        #[cfg(target_arch = "x86")]
        v.push(("lowram", crate::crash::low::ram()));
        v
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

/// Huella del juego: el código y los datos de moh.exe (sus secciones `.text`, `.rdata` y `.data`, sin las entradas de
/// depuración, que cambian en cada enlace). Las huellas de la memoria solo se pueden comparar con el mismo juego,
/// porque la memoria guarda punteros (y valores sacados de ellos, como la comprobación de las cabeceras del montón);
/// moh.exe no lleva nada del motor (build.rs), así que un cambio en Rust no la cambia y las grabaciones se siguen
/// comparando.
pub fn exe_hash() -> u64 {
    std::env::current_exe().ok().and_then(|p| std::fs::read(p).ok()).map_or(0, |d| game_hash(d).unwrap_or(0))
}

fn game_hash(mut d: Vec<u8>) -> Option<u64> {
    let u16_at = |d: &[u8], o: usize| Some(u16::from_le_bytes(d.get(o..o + 2)?.try_into().ok()?) as usize);
    let u32_at = |d: &[u8], o: usize| Some(u32::from_le_bytes(d.get(o..o + 4)?.try_into().ok()?) as usize);
    let pe = u32_at(&d, 0x3C)?;
    let (nsec, opt) = (u16_at(&d, pe + 6)?, u16_at(&d, pe + 20)?);
    let o = pe + 24;
    // El directorio de depuración (entrada 6 de los de datos, en PE32 desde +96).
    let (dd_rva, dd_size) = (u32_at(&d, o + 96 + 6 * 8)?, u32_at(&d, o + 96 + 6 * 8 + 4)?);
    let mut secs = Vec::new();
    for i in 0..nsec {
        let s = o + opt + i * 40;
        let name = d.get(s..s + 8)?.to_vec();
        secs.push((name, u32_at(&d, s + 12)?, u32_at(&d, s + 16)?, u32_at(&d, s + 20)?));
    }
    let to_off = |rva: usize| secs.iter().find(|s| (s.1..s.1 + s.2).contains(&rva)).map(|s| s.3 + rva - s.1);
    if dd_size > 0 {
        let off = to_off(dd_rva)?;
        let mut zero = vec![(off, dd_size)];
        for k in 0..dd_size / 28 {
            zero.push((u32_at(&d, off + k * 28 + 24)?, u32_at(&d, off + k * 28 + 16)?));
        }
        for (a, n) in zero {
            d.get_mut(a..a + n)?.fill(0);
        }
    }
    let mut h = 0u64;
    for (name, _, size, raw) in &secs {
        if [&b".text"[..], b".rdata", b".data"]
            .iter()
            .any(|n| name.starts_with(n) && name[n.len()..].iter().all(|&c| c == 0))
        {
            h = (h ^ hash(d.get(*raw..raw + size)?)).wrapping_mul(0x9E37_79B9_7F4A_7C15).rotate_left(17);
        }
    }
    Some(h)
}

struct Recording {
    /// Huella del ejecutable con que se grabó.
    exe: u64,
    regions: Vec<String>,
    env: Vec<(String, String)>,
    card: Vec<u8>,
    /// (botones, banderas, ratón de cada jugador, huellas) de cada retrazado.
    frames: Vec<(u32, u8, [(i32, i32); 2], Vec<u64>)>,
    /// Las partidas a dos sin menús, en orden (desde la versión 5; None en las anteriores).
    matches: Option<std::collections::VecDeque<crate::lobby::Match>>,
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
        let mut matches = std::collections::VecDeque::new();
        let mice = match v {
            ..=2 => 0,
            3 => 1,
            _ => 2,
        };
        let size = 5 + 8 * mice + 8 * regions.len();
        while r.len() >= size {
            let b = u32::from_le_bytes(rd(r)?);
            let f = rd::<1>(r)?[0];
            let mut m = [(0, 0); 2];
            for mm in m.iter_mut().take(mice) {
                *mm = (i32::from_le_bytes(rd(r)?), i32::from_le_bytes(rd(r)?));
            }
            let h = (0..regions.len()).map(|_| rd(r).map(u64::from_le_bytes)).collect::<Result<_, _>>()?;
            if v >= 5 && f & 8 != 0 {
                let c = rd::<8>(r)?;
                matches.push_back(crate::lobby::Match::from_bytes(&c).ok_or_else(|| bad("partida que no vale"))?);
            }
            frames.push((b, f, m, h));
        }
        REPLAY_VERSION.store(v, std::sync::atomic::Ordering::Relaxed);
        Ok(Recording { exe, regions, env, card, frames, matches: (v >= 5).then_some(matches) })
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
    /// Partida que ha empezado desde la última entrada grabada (va con la siguiente).
    new_match: Option<crate::lobby::Match>,
    /// Con rollback (net.rs): las entradas grabadas aún sin confirmar, por retrazado. Un retrazado rehecho reescribe
    /// la suya; `flush` escribe las que ya no pueden cambiar.
    pending: std::collections::BTreeMap<u32, Vec<u8>>,
}

static mut STATE: Option<State> = None;

fn state() -> &'static mut State {
    unsafe { (*addr_of_mut!(STATE)).as_mut().expect("replay::init") }
}

static CARD: OnceLock<Option<Vec<u8>>> = OnceLock::new();
/// La versión de la grabación que se repite (la de ahora si no se repite ninguna).
static REPLAY_VERSION: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(VERSION);

/// Si los triángulos que el NCLIP descarta por redondear a píxeles se miran con su posición exacta (game/comp.rs):
/// cambia la memoria del juego, así que no en las grabaciones de antes (versión 5 o menos).
pub fn exact_cull() -> bool {
    REPLAY_VERSION.load(std::sync::atomic::Ordering::Relaxed) >= 6
}

/// Si la pantalla de carga dura al menos 3 s (extras.rs): son retrazados de más antes de la misión, así que no en las
/// grabaciones de antes (versión 6 o menos).
pub fn load_hold() -> bool {
    REPLAY_VERSION.load(std::sync::atomic::Ordering::Relaxed) >= 7
}

/// La tarjeta con la que empieza el juego si no es la del archivo: la de la grabación que se está repitiendo o, en red, la
/// del anfitrión (None si es la del archivo).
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
                // Para depurar: MOH_REPLAY_ENV=K=V,K=V cambia lo grabado (las huellas ya no se comparan).
                if let Ok(over) = std::env::var("MOH_REPLAY_ENV") {
                    for kv in over.split(',') {
                        if let Some((k, v)) = kv.split_once('=') {
                            std::env::set_var(k.trim(), v.trim());
                        }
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
                // MOH_REPLAY_COMPARE=1: compara aunque se grabara con otro ejecutable.
                let same_exe = (rec.exe == exe_hash() || std::env::var_os("MOH_REPLAY_COMPARE").is_some())
                    && std::env::var_os("MOH_REPLAY_ENV").is_none();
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
        let img = crate::net::card().unwrap_or_else(crate::psx::card::image);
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
    let _ = CARD.set(card.or_else(crate::net::card));
    unsafe { STATE = Some(State { mode, hashes: Vec::new(), tick: 0, dump_at, new_match: None, pending: Default::default() }) };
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
    // Con rollback la VRAM no cuenta: al rehacer retrazados no se pinta, y cada PC rehace los suyos. Tampoco en las
    // misiones con el renderizador por GPU, que no la pinta (psx/gpu.rs, `soft_skip`). 0 = sin huella.
    let no_vram = crate::net::rollback_active() || crate::psx::gpu::soft_skip();
    s.hashes.extend(regions().iter().map(|r| if no_vram && r.0 == "vram" { 0 } else { hash(r.1) }));
    let Mode::Replay(r) = &mut s.mode else { return };
    if !r.same_exe {
        return;
    }
    let Some(want) = r.rec.frames.get(n as usize).map(|f| &f.3) else {
        return;
    };
    let names: Vec<&str> = regions().iter().map(|r| r.0).collect();
    let ignore = ignored();
    let diff: Vec<&str> = r
        .map
        .iter()
        .zip(want)
        .zip(&r.rec.regions)
        .filter(|((idx, w), name)| {
            **w != 0
                && idx.is_some_and(|i| s.hashes[i] != 0 && s.hashes[i] != **w)
                && !ignore.iter().any(|g| g == *name)
        })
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

/// Con rollback: escribe las entradas grabadas de los retrazados anteriores a `limit`, que ya no van a cambiar.
pub fn flush(limit: u32) {
    let s = state();
    let Mode::Record(f) = &mut s.mode else { return };
    while let Some(e) = s.pending.first_entry() {
        if *e.key() >= limit {
            break;
        }
        let bytes = e.remove();
        if let Err(err) = f.write_all(&bytes) {
            crate::log!("grabación: no se puede escribir: {err}");
            s.mode = Mode::Off;
            return;
        }
    }
}

/// `MOH_REPLAY_IGNORE=vram,spu`: regiones que no se comparan al repetir (por ejemplo, la VRAM con `MOH_NODRAW`).
fn ignored() -> &'static [String] {
    static I: std::sync::OnceLock<Vec<String>> = std::sync::OnceLock::new();
    I.get_or_init(|| {
        std::env::var("MOH_REPLAY_IGNORE")
            .map(|v| v.split(',').map(|s| s.trim().to_string()).filter(|s| !s.is_empty()).collect())
            .unwrap_or_default()
    })
}

/// La huella de toda la memoria del juego al principio de este retrazado (para comparar con el otro PC en red): la de
/// las regiones que ya se ha calculado `on_vsync`, o la calcula.
pub fn frame_hash() -> u64 {
    let s = state();
    let fold = |h: &mut dyn Iterator<Item = u64>| {
        h.fold(0u64, |a, x| (a ^ x).wrapping_mul(0x9E37_79B9_7F4A_7C15).rotate_left(17))
    };
    // Sin la VRAM: con rollback, cada PC rehace (sin pintar) retrazados distintos; lo que juega es lo demás.
    let regs = regions();
    if matches!(s.mode, Mode::Off) {
        fold(&mut regs.iter().filter(|r| r.0 != "vram").map(|r| hash(r.1)))
    } else {
        fold(&mut s.hashes.iter().zip(&regs).filter(|(_, r)| r.0 != "vram").map(|(h, _)| *h))
    }
}

/// Si se está repitiendo una grabación que guarda las partidas sin menús: la siguiente (None si ya no hay más, y
/// entonces va la shell). Si no, None.
pub fn next_match() -> Option<Option<crate::lobby::Match>> {
    match &mut state().mode {
        Mode::Replay(r) => r.rec.matches.as_mut().map(|q| q.pop_front()),
        _ => None,
    }
}

/// Empieza una partida sin menús: se guarda con la entrada del siguiente retrazado.
pub fn record_match(m: crate::lobby::Match) {
    let s = state();
    if matches!(s.mode, Mode::Record(_)) {
        s.new_match = Some(m);
    }
}

/// Los botones de este retrazado (puerto 1 en los 16 bits bajos, puerto 2 en los altos, si hay mando 2 y el ratón de
/// cada jugador): los que dan los jugadores, o los de la grabación si se está repitiendo una.
pub fn input(buttons: u32, pad2: bool, mice: [Mouse; 2]) -> (u32, bool, [Mouse; 2]) {
    let s = state();
    let n = s.tick;
    match &mut s.mode {
        Mode::Off | Mode::Hash => (buttons, pad2, mice),
        Mode::Record(f) => {
            let mut e = Vec::with_capacity(29 + 8 * s.hashes.len());
            e.extend_from_slice(&buttons.to_le_bytes());
            let m = s.new_match.take();
            e.push(pad2 as u8 | (mice[0].on as u8) << 1 | (mice[1].on as u8) << 2 | (m.is_some() as u8) << 3);
            for m in &mice {
                e.extend_from_slice(&m.dx.to_le_bytes());
                e.extend_from_slice(&m.dy.to_le_bytes());
            }
            for h in &s.hashes {
                e.extend_from_slice(&h.to_le_bytes());
            }
            if let Some(m) = m {
                e.extend_from_slice(&m.to_bytes());
            }
            if crate::net::rollback_active() {
                s.pending.insert(n, e);
                return (buttons, pad2, mice);
            }
            if let Err(err) = f.write_all(&e) {
                crate::log!("grabación: no se puede escribir: {err}");
                s.mode = Mode::Off;
            }
            (buttons, pad2, mice)
        }
        Mode::Replay(r) => match r.rec.frames.get(n as usize) {
            Some(&(b, f, m, _)) => {
                let mouse = |p: usize| Mouse { on: f & (2 << p) != 0, dx: m[p].0, dy: m[p].1 };
                (b, f & 1 != 0, [mouse(0), mouse(1)])
            }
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
                (buttons, pad2, mice)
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
