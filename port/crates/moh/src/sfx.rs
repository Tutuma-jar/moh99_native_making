//! Los sonidos de los menús originales en la sala de espera (lobby.rs): mover, aceptar, volver y no se puede.
//!
//! Son muestras del banco de la shell (`global\sound\Shell.VAB`, dentro de `DATA\GLOBAL.RSC`), las mismas que toca
//! `PlaySfx` en los menús (src/shell/inlines.h). Aquí no pasan por la SPU emulada: se decodifican del disco a PCM y se
//! mezclan aparte, directamente a la salida de sonido (audio.rs), así que ni la RAM de sonido ni la huella del estado
//! (replay.rs) se enteran. La sala no mueve el reloj del juego, así que nadie más entrega sonido mientras tanto.

use crate::audio;
use std::time::Instant;

/// Índices de las muestras del banco (src/shell/shell.h).
pub const MOVE: usize = 5;
pub const ACCEPT: usize = 6;
pub const BACK: usize = 7;
pub const DENIED: usize = 0x17;

/// Una muestra decodificada y su tono de la SPU (0x1000 = 44 100 Hz).
struct Sample {
    pcm: Vec<i16>,
    pitch: u32,
}

/// Una que suena: cuál y por dónde va (16.12).
struct Voice {
    sample: usize,
    pos: u64,
}

struct Sfx {
    samples: Vec<Sample>,
    voices: Vec<Voice>,
    last: Option<Instant>,
}

static mut SFX: Option<Sfx> = None;

fn sfx() -> &'static mut Sfx {
    unsafe { (*std::ptr::addr_of_mut!(SFX)).get_or_insert_with(load) }
}

const POS: [i32; 5] = [0, 60, 115, 98, 122];
const NEG: [i32; 5] = [0, 0, -52, -55, -60];

/// ADPCM de la SPU a PCM, hasta el bloque con la bandera de fin.
fn adpcm(b: &[u8]) -> Vec<i16> {
    let mut out = Vec::new();
    let mut hist = [0i32; 2];
    for blk in b.chunks_exact(16) {
        let shift = match (blk[0] & 0xF) as i32 {
            s if s > 12 => 9,
            s => s,
        };
        let f = (((blk[0] >> 4) & 7) as usize).min(4);
        for k in 0..28 {
            let nib = (blk[2 + k / 2] >> ((k & 1) * 4)) & 0xF;
            let s = ((((nib as u16) << 12) as i16) as i32) >> shift;
            let s = (s + ((hist[0] * POS[f] + hist[1] * NEG[f] + 32) >> 6)).clamp(-0x8000, 0x7FFF);
            hist = [s, hist[0]];
            out.push(s as i16);
        }
        if blk[1] & 1 != 0 {
            break;
        }
    }
    out
}

/// Las muestras de un VAB: cabecera de 0x20, 128 programas de 0x10, 16 tonos de 0x20 por programa, la tabla de
/// tamaños de las muestras (256 u16, en unidades de 8 bytes, desde la 1) y el cuerpo con todas seguidas.
fn vab(v: &[u8]) -> Vec<Sample> {
    let u16_at = |o: usize| v.get(o..o + 2).map(|b| u16::from_le_bytes([b[0], b[1]]) as usize);
    if v.get(0..4) != Some(b"pBAV") {
        return Vec::new();
    }
    let (Some(ps), Some(vs)) = (u16_at(0x12), u16_at(0x16)) else {
        return Vec::new();
    };
    let head = (ps << 9) + 0xA20;
    let sizes: Vec<usize> = (0..256).map(|i| u16_at(head - 0x200 + 2 * i).unwrap_or(0) * 8).collect();
    let mut off = head;
    let mut out = Vec::new();
    for idx in 0..vs.min(255) {
        off += sizes[idx];
        let len = sizes[idx + 1];
        let pcm = v.get(off..off + len).map(adpcm).unwrap_or_default();
        // El tono, por la nota central del tono que usa la muestra (Vab_TonePitch: la tabla g_ToneRateTbl es la
        // escala temperada con 0x1000 en la 60, y no pasa de ahí).
        let pitch = (0..ps * 16)
            .map(|t| 0x820 + t * 0x20)
            .find(|&t| u16_at(t + 0x16) == Some(idx + 1))
            .and_then(|t| v.get(t + 4))
            .map_or(0x800, |&c| ((4096.0 * 2f64.powf((60.0 - c as f64) / 12.0)).round() as u32).min(0x1000));
        out.push(Sample { pcm, pitch });
    }
    out
}

fn load() -> Sfx {
    let samples = crate::assets::file("DATA\\GLOBAL.RSC")
        .and_then(|d| {
            crate::assets::rsc(&d)
                .into_iter()
                .find(|(name, _)| name.to_ascii_lowercase().ends_with("shell.vab"))
                .map(|(_, b)| vab(b))
        })
        .unwrap_or_default();
    if samples.is_empty() {
        crate::log!("sala: no encuentro los sonidos de los menús (Shell.VAB)");
    } else {
        let info = |i: usize| samples.get(i).map_or((0, 0), |s| (s.pcm.len(), s.pitch));
        crate::log!(
            "sala: {} sonidos de los menús (mover {:?}, aceptar {:?}, volver {:?}, no {:?}; muestras y tono)",
            samples.len(),
            info(MOVE),
            info(ACCEPT),
            info(BACK),
            info(DENIED)
        );
    }
    Sfx { samples, voices: Vec::new(), last: None }
}

/// Toca la muestra `i` del banco de los menús.
pub fn play(i: usize) {
    let s = sfx();
    if s.samples.get(i).is_some_and(|m| !m.pcm.is_empty()) {
        // Como en los menús, un sonido nuevo del mismo tipo corta el anterior.
        s.voices.retain(|v| v.sample != i);
        s.voices.push(Voice { sample: i, pos: 0 });
    }
}

/// Entrega a la tarjeta el sonido del rato pasado desde la última vez (se llama en cada fotograma de la sala).
pub fn pump() {
    let s = sfx();
    let now = Instant::now();
    let n = s.last.map_or(0, |t| (now.duration_since(t).as_secs_f64() * audio::RATE as f64) as usize).min(4410);
    s.last = Some(now);
    if n == 0 {
        return;
    }
    let mut out = vec![0i16; n * 2];
    for v in &mut s.voices {
        let m = &s.samples[v.sample];
        for o in out.chunks_exact_mut(2) {
            let i = (v.pos >> 12) as usize;
            let Some(&a) = m.pcm.get(i) else {
                break;
            };
            let b = m.pcm.get(i + 1).copied().unwrap_or(0) as i32;
            let x = a as i32 + (((b - a as i32) * (v.pos & 0xFFF) as i32) >> 12);
            // El volumen de los menús: 0x6E de 0x7F en cada lado (Sfx_OpenBank).
            let x = (x * 0x3700) >> 14;
            o[0] = (o[0] as i32 + x).clamp(-0x8000, 0x7FFF) as i16;
            o[1] = (o[1] as i32 + x).clamp(-0x8000, 0x7FFF) as i16;
            v.pos += m.pitch as u64;
        }
    }
    s.voices.retain(|v| ((v.pos >> 12) as usize) < s.samples[v.sample].pcm.len());
    audio::submit(&out);
}

/// Al salir de la sala: lo que quede sonando se corta y el próximo `pump` empieza de cero.
pub fn stop() {
    let s = sfx();
    s.voices.clear();
    s.last = None;
}
