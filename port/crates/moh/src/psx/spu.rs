//! La SPU (el chip de sonido) por software, y lo que el juego usa de libspu y libsnd.
//!
//! La SPU tenía 512 KB de RAM propia con las muestras en ADPCM (bloques de 16 bytes: cabecera, banderas y 28
//! muestras de 4 bits) y 24 voces. Cada voz lee bloques desde su dirección de inicio al ritmo de su tono (0x1000 =
//! 44 100 Hz), los decodifica, los multiplica por su envolvente ADSR y por su volumen de cada lado. Las banderas de un
//! bloque marcan dónde empieza el bucle y dónde acaba la muestra (y si vuelve al bucle o se calla). Además, una
//! dirección de IRQ: cuando una voz lee ese bloque, salta una interrupción (la música de los niveles la usa para saber
//! cuándo rellenar su búfer doble, src/level/music.c).
//!
//! Aquí la SPU mezcla, en el hilo del juego, las muestras que tocan por el reloj (`pump`, en cada retrazado y mientras
//! se espera a un fotograma de vídeo), con el audio del CD (XA, de stream.rs) encima, y las entrega a `audio`. Los
//! callbacks del juego (IRQ, fin de transferencia) se llaman también en el hilo del juego: el de IRQ al acabar la
//! mezcla, el de transferencia al acabar `SpuWrite`, que aquí es instantánea. Lo que no se emula: la reverberación (el
//! juego no le manda ninguna voz: ver SsUtReverbOn), el ruido, la modulación entre voces y el barrido de volumen; la
//! interpolación es lineal en vez de gaussiana.

use crate::audio;
use std::collections::VecDeque;

pub const RAM_SIZE: usize = 512 * 1024;
const VOICES: usize = 24;
/// Muestras por fotograma (44 100 / 60).
const FRAME_SAMPLES: usize = (audio::RATE / 60) as usize;

/// Fases de la envolvente.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Phase {
    Off,
    Attack,
    Decay,
    Sustain,
    Release,
}

/// Una voz: sus registros (lo que escribe libspu) y su estado de reproducción.
#[derive(Clone, Copy)]
struct Voice {
    // Registros.
    vol_l: i16,
    vol_r: i16,
    pitch: u16,
    start: u32,
    loop_addr: u32,
    ar: u8,
    dr: u8,
    sr: u8,
    rr: u8,
    sl: u8,
    a_exp: bool,
    s_exp: bool,
    s_dec: bool,
    r_exp: bool,
    // Estado.
    phase: Phase,
    level: i32,
    env_counter: i32,
    cur: u32,
    /// Al leer un bloque con la bandera de inicio de bucle se apunta ahí `loop_addr`, salvo que el juego la haya
    /// fijado con la voz sonando.
    ignore_loop: bool,
    flags: u8,
    /// Posición dentro del bloque: muestra en los bits 12 y siguientes, fracción en los 12 de abajo.
    counter: u32,
    samples: [i16; 28],
    /// Las dos últimas muestras decodificadas (el filtro ADPCM sigue con ellas en el bloque siguiente).
    hist: [i32; 2],
    /// La muestra anterior a la actual, para interpolar.
    prev: i16,
}

impl Voice {
    const fn new() -> Self {
        Voice {
            vol_l: 0,
            vol_r: 0,
            pitch: 0,
            start: 0x1000,
            loop_addr: 0x1000,
            ar: 0,
            dr: 0,
            sr: 0,
            rr: 0,
            sl: 0,
            a_exp: false,
            s_exp: false,
            s_dec: false,
            r_exp: false,
            phase: Phase::Off,
            level: 0,
            env_counter: 0,
            cur: 0,
            ignore_loop: false,
            flags: 0,
            counter: 0,
            samples: [0; 28],
            hist: [0; 2],
            prev: 0,
        }
    }

    /// Un paso de la envolvente (uno por muestra), como el hardware: la tasa de 7 bits es desplazamiento (5) y paso
    /// (2); con desplazamientos grandes el cambio llega cada 2^(despl-11) muestras.
    fn step_envelope(&mut self) {
        // El decaimiento acaba al llegar al nivel de sostenido; se mira antes del paso para que con el sostenido al
        // máximo (el que usa el juego) la voz no pierda la mitad del volumen en un solo paso exponencial.
        if self.phase == Phase::Decay && self.level <= ((self.sl as i32 + 1) << 11) {
            self.phase = Phase::Sustain;
        }
        let (rate, dec, exp) = match self.phase {
            Phase::Off => return,
            Phase::Attack => (self.ar as i32, false, self.a_exp),
            Phase::Decay => ((self.dr as i32) << 2, true, true),
            Phase::Sustain => (self.sr as i32, self.s_dec, self.s_exp),
            Phase::Release => ((self.rr as i32) << 2, true, self.r_exp),
        };
        let shift = rate >> 2;
        let mut step = if dec { -8 + (rate & 3) } else { 7 - (rate & 3) };
        step <<= (11 - shift).max(0);
        let mut inc = 0x8000 >> (shift - 11).clamp(0, 31);
        if exp && !dec && self.level > 0x6000 {
            if rate < 44 {
                step >>= 2;
            } else {
                inc >>= 2;
            }
        }
        if exp && dec {
            step = step * self.level >> 15;
        }
        self.env_counter += inc.max(if rate >= 0x7F { 0 } else { 1 });
        if self.env_counter < 0x8000 {
            return;
        }
        self.env_counter = 0;
        self.level = (self.level + step).clamp(0, 0x7FFF);
        match self.phase {
            Phase::Attack if self.level >= 0x7FFF => self.phase = Phase::Decay,
            Phase::Decay if self.level <= ((self.sl as i32 + 1) << 11) => self.phase = Phase::Sustain,
            Phase::Release if self.level == 0 => self.phase = Phase::Off,
            _ => {}
        }
    }
}

#[derive(Clone)]
struct Spu {
    ram: Vec<u8>,
    voices: [Voice; VOICES],
    /// Voces encendidas según libspu (SpuSetKey): lo que distingue "sonando" de "acabada" en SpuGetAllKeysStatus.
    key_on: u32,
    master_l: i16,
    master_r: i16,
    mono: bool,
    mute: bool,
    irq_addr: u32,
    irq_on: bool,
    /// Ya saltó y nadie ha vuelto a armarla (SpuSetIRQ).
    irq_fired: bool,
    irq_pending: bool,
    irq_cb: Option<extern "C" fn()>,
    transfer_cb: Option<extern "C" fn()>,
    transfer_addr: u32,
    /// libsnd: dónde está en la RAM de sonido el cuerpo de cada VAB abierto (dirección, tamaño).
    vabs: [Option<(u32, u32)>; 16],
    out: Vec<i16>,
    /// Audio del CD (XA) por sonar, a `cd_rate` Hz, y la posición entre `cd_prev` y `cd_cur` (16.16).
    cd: VecDeque<(i16, i16)>,
    cd_rate: u32,
    cd_pos: u32,
    cd_prev: (i16, i16),
    cd_cur: (i16, i16),
    /// DsMix: izquierdo→izquierdo, izquierdo→derecho, derecho→derecho, derecho→izquierdo (0x80 = tal cual).
    cd_mix: [u8; 4],
    /// Volumen del CD en la SPU (SpuSetCommonCDVolume, o SsSetSerialVol × 256).
    cd_vol_l: i16,
    cd_vol_r: i16,
    /// Muestras mezcladas (la hora del reloj del juego hasta la que va la mezcla).
    produced: u64,
}

static mut SPU: Option<Spu> = None;

/// Para los savestates (savestate.rs): toda la SPU menos el audio ya mezclado que espera a la tarjeta de sonido
/// (`out`), que no es del juego. La RAM va aparte (`.1`) para copiarla sin pedir memoria nueva.
pub struct Snap(Spu, Vec<u8>);

/// La SPU sin su RAM ni lo mezclado (barata de copiar).
fn regs(s: &mut Spu) -> Spu {
    let ram = std::mem::take(&mut s.ram);
    let out = std::mem::take(&mut s.out);
    let r = s.clone();
    s.ram = ram;
    s.out = out;
    r
}

pub fn save() -> Snap {
    let s = spu();
    Snap(regs(s), s.ram.clone())
}

/// Como `save`, en una copia que ya existe (sin pedir memoria).
pub fn save_into(snap: &mut Snap) {
    let s = spu();
    snap.0 = regs(s);
    snap.1.clear();
    snap.1.extend_from_slice(&s.ram);
}

pub fn load(snap: &Snap) {
    let s = spu();
    let mut ram = std::mem::take(&mut s.ram);
    let out = std::mem::take(&mut s.out);
    *s = snap.0.clone();
    ram.copy_from_slice(&snap.1);
    s.ram = ram;
    s.out = out;
}

/// La SPU (todo pasa en el hilo del juego).
fn spu() -> &'static mut Spu {
    unsafe {
        (*std::ptr::addr_of_mut!(SPU)).get_or_insert_with(|| Spu {
            ram: vec![0; RAM_SIZE],
            voices: [Voice::new(); VOICES],
            key_on: 0,
            master_l: 0x3FFF,
            master_r: 0x3FFF,
            mono: false,
            mute: false,
            irq_addr: 0,
            irq_on: false,
            irq_fired: false,
            irq_pending: false,
            irq_cb: None,
            transfer_cb: None,
            transfer_addr: 0x1000,
            vabs: [None; 16],
            out: Vec::with_capacity(FRAME_SAMPLES * 2),
            cd: VecDeque::new(),
            cd_rate: 37_800,
            cd_pos: 0,
            cd_prev: (0, 0),
            cd_cur: (0, 0),
            cd_mix: [0x80, 0, 0x80, 0],
            cd_vol_l: 0x7FFF,
            cd_vol_r: 0x7FFF,
            produced: 0,
        })
    }
}

const POS: [i32; 5] = [0, 60, 115, 98, 122];
const NEG: [i32; 5] = [0, 0, -52, -55, -60];

impl Spu {
    /// Lee y decodifica el bloque de `v.cur`; si en él está la dirección de IRQ, la IRQ salta.
    fn decode_block(&mut self, i: usize) {
        let v = &mut self.voices[i];
        let a = (v.cur as usize) & (RAM_SIZE - 16);
        if self.irq_on && !self.irq_fired && (a as u32..a as u32 + 16).contains(&self.irq_addr) {
            self.irq_fired = true;
            self.irq_pending = true;
        }
        let b = &self.ram[a..a + 16];
        let mut shift = (b[0] & 0xF) as i32;
        if shift > 12 {
            shift = 9;
        }
        let filter = (((b[0] >> 4) & 7) as usize).min(4);
        v.flags = b[1];
        if v.flags & 4 != 0 && !v.ignore_loop {
            v.loop_addr = a as u32;
        }
        let (f0, f1) = (POS[filter], NEG[filter]);
        for k in 0..28 {
            let nib = (b[2 + k / 2] >> ((k & 1) * 4)) & 0xF;
            let s = ((((nib as u16) << 12) as i16) as i32) >> shift;
            let s = (s + ((v.hist[0] * f0 + v.hist[1] * f1 + 32) >> 6)).clamp(-0x8000, 0x7FFF);
            v.hist[1] = v.hist[0];
            v.hist[0] = s;
            v.samples[k] = s as i16;
        }
    }

    fn key_on(&mut self, i: usize) {
        let v = &mut self.voices[i];
        v.cur = v.start & !7;
        v.ignore_loop = false;
        v.level = 0;
        v.env_counter = 0;
        v.phase = Phase::Attack;
        v.counter = 0;
        v.hist = [0; 2];
        v.prev = 0;
        self.decode_block(i);
    }

    fn key_off(&mut self, i: usize) {
        let v = &mut self.voices[i];
        if v.phase != Phase::Off {
            v.phase = Phase::Release;
            v.env_counter = 0;
        }
    }

    /// La muestra siguiente de la voz `i`, ya con la envolvente.
    fn voice_sample(&mut self, i: usize) -> i32 {
        let v = &mut self.voices[i];
        if v.phase == Phase::Off {
            return 0;
        }
        let idx = (v.counter >> 12) as usize;
        let frac = (v.counter & 0xFFF) as i32;
        let cur = v.samples[idx] as i32;
        let prev = if idx > 0 { v.samples[idx - 1] as i32 } else { v.prev as i32 };
        let s = prev + (((cur - prev) * frac) >> 12);
        let out = (s * v.level) >> 15;
        v.step_envelope();
        v.counter += (v.pitch as u32).min(0x3FFF);
        if (v.counter >> 12) as usize >= 28 {
            v.counter -= 28 << 12;
            v.prev = v.samples[27];
            // Fin de bloque: con la bandera de fin, al bucle; si además no tiene la de repetir, la voz se calla.
            if v.flags & 1 != 0 {
                v.cur = v.loop_addr;
                if v.flags & 2 == 0 {
                    v.phase = Phase::Off;
                    v.level = 0;
                }
            } else {
                v.cur = (v.cur + 16) & (RAM_SIZE as u32 - 1);
            }
            if v.phase != Phase::Off {
                self.decode_block(i);
            }
        }
        out
    }

    /// La muestra siguiente del audio del CD, remuestreada a 44 100 Hz (interpolación lineal), con su mezcla.
    fn cd_sample(&mut self) -> (i32, i32) {
        if self.cd.is_empty() && self.cd_cur == (0, 0) && self.cd_prev == (0, 0) {
            return (0, 0);
        }
        self.cd_pos += ((self.cd_rate as u64) << 16).div_euclid(audio::RATE as u64) as u32;
        while self.cd_pos >= 0x10000 {
            self.cd_pos -= 0x10000;
            self.cd_prev = self.cd_cur;
            self.cd_cur = self.cd.pop_front().unwrap_or((0, 0));
        }
        let f = self.cd_pos as i32;
        let lerp = |a: i16, b: i16| a as i32 + (((b as i32 - a as i32) * f) >> 16);
        let (l, r) = (lerp(self.cd_prev.0, self.cd_cur.0), lerp(self.cd_prev.1, self.cd_cur.1));
        let m = self.cd_mix.map(|v| v as i32);
        let ol = (l * m[0] + r * m[3]) >> 7;
        let or = (r * m[2] + l * m[1]) >> 7;
        ((ol * self.cd_vol_l as i32) >> 15, (or * self.cd_vol_r as i32) >> 15)
    }

    fn mix(&mut self, n: usize) {
        self.out.clear();
        for _ in 0..n {
            let (mut l, mut r) = self.cd_sample();
            for i in 0..VOICES {
                let s = self.voice_sample(i);
                if s != 0 {
                    let v = &self.voices[i];
                    l += (s * v.vol_l as i32) >> 14;
                    r += (s * v.vol_r as i32) >> 14;
                }
            }
            l = (l.clamp(-0x8000, 0x7FFF) * self.master_l as i32) >> 14;
            r = (r.clamp(-0x8000, 0x7FFF) * self.master_r as i32) >> 14;
            if self.mono {
                l = (l + r) >> 1;
                r = l;
            }
            if self.mute {
                l = 0;
                r = 0;
            }
            self.out.push(l.clamp(-0x8000, 0x7FFF) as i16);
            self.out.push(r.clamp(-0x8000, 0x7FFF) as i16);
        }
    }
}

/// Mezcla lo que toca hasta la hora del reloj del juego (clock.rs), lo entrega a la tarjeta y, si la IRQ saltó, llama
/// al callback del juego. Se llama en cada retrazado y mientras se espera a un vídeo: así el sonido no depende de
/// cuántos retrazados pida el juego.
pub fn pump() {
    crate::psx::stream::advance();
    let s = spu();
    let due = crate::clock::now();
    if due <= s.produced {
        return;
    }
    let n = (due - s.produced) as usize;
    s.produced = due;
    s.mix(n);
    // Al rehacer retrazados (rollback) se mezcla igual (la SPU avanza y salta su IRQ), pero no suena: ya sonó.
    if !crate::psx::sys::resim() {
        audio::submit(&s.out);
    }
    if std::mem::take(&mut s.irq_pending) {
        if let Some(cb) = s.irq_cb {
            cb();
        }
    }
}

/// La RAM de sonido (replay.rs la resume en la huella del estado).
pub fn ram() -> &'static [u8] {
    &spu().ram
}

/// Las voces de una máscara de bits.
fn each_voice(mask: u32, mut f: impl FnMut(usize)) {
    for i in 0..VOICES {
        if mask & (1 << i) != 0 {
            f(i);
        }
    }
}

fn voice(v: i32) -> Option<&'static mut Voice> {
    spu().voices.get_mut(v as usize)
}

// ---- libspu ----

fn reset() {
    let s = spu();
    s.voices = [Voice::new(); VOICES];
    s.key_on = 0;
    s.irq_on = false;
    s.irq_fired = false;
    s.irq_pending = false;
    s.irq_cb = None;
    s.transfer_cb = None;
}

#[no_mangle]
pub extern "C" fn SpuInit() {
    reset();
}

#[no_mangle]
pub extern "C" fn SpuInitHot() {
    reset();
}

#[no_mangle]
pub extern "C" fn SpuSetCommonMasterVolume(l: i32, r: i32) {
    let s = spu();
    s.master_l = l as i16;
    s.master_r = r as i16;
}

/// Audio del CD decodificado (stream.rs), a `rate` Hz. Como mucho, dos segundos en espera.
pub fn cd_push(samples: &[(i16, i16)], rate: u32) {
    let s = spu();
    s.cd_rate = rate;
    s.cd.extend(samples.iter().copied());
    let max = rate as usize * 2;
    if s.cd.len() > max {
        let extra = s.cd.len() - max;
        s.cd.drain(..extra);
    }
}

/// Sin audio del CD pendiente (el vídeo se cortó).
/// Lo que tarda en mezclarse el audio del CD que llega ahora: lo que ya tiene en cola.
pub fn cd_latency() -> std::time::Duration {
    let s = spu();
    std::time::Duration::from_secs_f64(s.cd.len() as f64 / s.cd_rate.max(1) as f64)
}

pub fn cd_clear() {
    let s = spu();
    s.cd.clear();
    s.cd_prev = (0, 0);
    s.cd_cur = (0, 0);
}

pub fn set_cd_mix(m: [u8; 4]) {
    spu().cd_mix = m;
}

/// Si el audio del CD entra en la mezcla: aquí siempre.
#[no_mangle]
pub extern "C" fn SpuSetCommonCDMix(_on: i32) {}

#[no_mangle]
pub extern "C" fn SpuSetCommonCDVolume(l: i32, r: i32) {
    let s = spu();
    s.cd_vol_l = l as i16;
    s.cd_vol_r = r as i16;
}

#[no_mangle]
pub extern "C" fn SpuSetVoiceVolume(v: i32, l: i32, r: i32) {
    if let Some(v) = voice(v) {
        v.vol_l = (l & 0x7FFF) as i16;
        v.vol_r = (r & 0x7FFF) as i16;
    }
}

#[no_mangle]
pub unsafe extern "C" fn SpuGetVoiceVolume(v: i32, l: *mut i16, r: *mut i16) {
    if let Some(v) = voice(v) {
        *l = v.vol_l;
        *r = v.vol_r;
    }
}

#[no_mangle]
pub extern "C" fn SpuSetVoicePitch(v: i32, pitch: i32) {
    if let Some(v) = voice(v) {
        v.pitch = pitch as u16;
    }
}

#[no_mangle]
pub unsafe extern "C" fn SpuGetVoicePitch(v: i32, pitch: *mut u16) {
    if let Some(v) = voice(v) {
        *pitch = v.pitch;
    }
}

#[no_mangle]
pub extern "C" fn SpuSetVoiceStartAddr(v: i32, addr: u32) {
    if let Some(v) = voice(v) {
        v.start = addr & (RAM_SIZE as u32 - 8);
    }
}

#[no_mangle]
pub extern "C" fn SpuSetVoiceLoopStartAddr(v: i32, addr: u32) {
    if let Some(v) = voice(v) {
        v.loop_addr = addr & (RAM_SIZE as u32 - 8);
        if v.phase != Phase::Off {
            v.ignore_loop = true;
        }
    }
}

/// Los modos de libspu: 1 lineal creciente, 3 lineal decreciente, 5 exponencial creciente, 7 exponencial
/// decreciente (2, 4 y 6, las variantes "inversas", como sus normales).
fn set_modes(v: &mut Voice, a: i32, s: i32, r: i32) {
    v.a_exp = a >= 5;
    v.s_exp = s >= 5;
    v.s_dec = matches!(s, 3 | 4 | 7);
    v.r_exp = r >= 5;
}

#[no_mangle]
pub extern "C" fn SpuSetVoiceADSRAttr(
    v: i32,
    ar: u16,
    dr: u16,
    sr: u16,
    rr: u16,
    sl: u16,
    a_mode: i32,
    s_mode: i32,
    r_mode: i32,
) {
    if let Some(v) = voice(v) {
        v.ar = (ar & 0x7F) as u8;
        v.dr = (dr & 0xF) as u8;
        v.sr = (sr & 0x7F) as u8;
        v.rr = (rr & 0x1F) as u8;
        v.sl = (sl & 0xF) as u8;
        set_modes(v, a_mode, s_mode, r_mode);
    }
}

/// SpuSetKey(1, voces) las enciende desde su dirección de inicio; SpuSetKey(0, voces) las pasa a la fase de
/// liberación.
#[no_mangle]
pub extern "C" fn SpuSetKey(on: i32, mask: u32) {
    let s = spu();
    if on != 0 {
        s.key_on |= mask;
        each_voice(mask, |i| s.key_on(i));
    } else {
        s.key_on &= !mask;
        each_voice(mask, |i| s.key_off(i));
    }
}

/// 24 bytes: 0 apagada, 1 sonando, 2 apagada con la envolvente aún bajando, 3 encendida pero ya callada.
#[no_mangle]
pub unsafe extern "C" fn SpuGetAllKeysStatus(status: *mut u8) {
    let s = spu();
    for i in 0..VOICES {
        let on = s.key_on & (1 << i) != 0;
        let env = s.voices[i].phase != Phase::Off && s.voices[i].level != 0;
        *status.add(i) = match (on, env) {
            (true, true) => 1,
            (true, false) => 3,
            (false, true) => 2,
            (false, false) => 0,
        };
    }
}

/// SpuVoiceAttr (src/shell/shell.h).
#[repr(C)]
pub struct SpuVoiceAttr {
    voice: u32,
    mask: u32,
    vl: i16,
    vr: i16,
    ml: i16,
    mr: i16,
    xl: i16,
    xr: i16,
    pitch: u16,
    note: u16,
    snote: u16,
    envx: i16,
    addr: u32,
    loop_addr: u32,
    a_mode: i32,
    s_mode: i32,
    r_mode: i32,
    ar: u16,
    dr: u16,
    sr: u16,
    rr: u16,
    sl: u16,
    adsr1: u16,
    adsr2: u16,
}

const SPU_VOICE_VOLL: u32 = 1 << 0;
const SPU_VOICE_VOLR: u32 = 1 << 1;
const SPU_VOICE_PITCH: u32 = 1 << 4;
const SPU_VOICE_WDSA: u32 = 1 << 7;
const SPU_VOICE_ADSR_AMODE: u32 = 1 << 8;
const SPU_VOICE_ADSR_SMODE: u32 = 1 << 9;
const SPU_VOICE_ADSR_RMODE: u32 = 1 << 10;
const SPU_VOICE_ADSR_AR: u32 = 1 << 11;
const SPU_VOICE_ADSR_DR: u32 = 1 << 12;
const SPU_VOICE_ADSR_SR: u32 = 1 << 13;
const SPU_VOICE_ADSR_RR: u32 = 1 << 14;
const SPU_VOICE_ADSR_SL: u32 = 1 << 15;
const SPU_VOICE_LSAX: u32 = 1 << 16;

/// Aplica los atributos marcados en `mask` a las voces de `voice` y las enciende.
#[no_mangle]
pub unsafe extern "C" fn SpuSetKeyOnWithAttr(at: *const SpuVoiceAttr) {
    let at = &*at;
    let m = at.mask;
    each_voice(at.voice, |i| {
        let v = &mut spu().voices[i];
        if m & SPU_VOICE_VOLL != 0 {
            v.vol_l = at.vl & 0x7FFF;
        }
        if m & SPU_VOICE_VOLR != 0 {
            v.vol_r = at.vr & 0x7FFF;
        }
        if m & SPU_VOICE_PITCH != 0 {
            v.pitch = at.pitch;
        }
        if m & SPU_VOICE_WDSA != 0 {
            v.start = at.addr & (RAM_SIZE as u32 - 8);
        }
        if m & SPU_VOICE_LSAX != 0 {
            v.loop_addr = at.loop_addr & (RAM_SIZE as u32 - 8);
        }
        let (mut a, mut s, mut r) = (if v.a_exp { 5 } else { 1 }, 1, if v.r_exp { 7 } else { 3 });
        if v.s_exp {
            s = if v.s_dec { 7 } else { 5 };
        } else if v.s_dec {
            s = 3;
        }
        if m & SPU_VOICE_ADSR_AMODE != 0 {
            a = at.a_mode;
        }
        if m & SPU_VOICE_ADSR_SMODE != 0 {
            s = at.s_mode;
        }
        if m & SPU_VOICE_ADSR_RMODE != 0 {
            r = at.r_mode;
        }
        set_modes(v, a, s, r);
        if m & SPU_VOICE_ADSR_AR != 0 {
            v.ar = (at.ar & 0x7F) as u8;
        }
        if m & SPU_VOICE_ADSR_DR != 0 {
            v.dr = (at.dr & 0xF) as u8;
        }
        if m & SPU_VOICE_ADSR_SR != 0 {
            v.sr = (at.sr & 0x7F) as u8;
        }
        if m & SPU_VOICE_ADSR_RR != 0 {
            v.rr = (at.rr & 0x1F) as u8;
        }
        if m & SPU_VOICE_ADSR_SL != 0 {
            v.sl = (at.sl & 0xF) as u8;
        }
    });
    SpuSetKey(1, at.voice);
}

/// Los atributos de la primera voz de `voice`.
#[no_mangle]
pub unsafe extern "C" fn SpuGetVoiceAttr(at: *mut SpuVoiceAttr) {
    let at = &mut *at;
    let Some(i) = (0..VOICES).find(|i| at.voice & (1 << i) != 0) else {
        return;
    };
    let v = &spu().voices[i];
    at.vl = v.vol_l;
    at.vr = v.vol_r;
    at.pitch = v.pitch;
    at.addr = v.start;
    at.loop_addr = v.loop_addr;
    at.envx = v.level as i16;
    at.ar = v.ar as u16;
    at.dr = v.dr as u16;
    at.sr = v.sr as u16;
    at.rr = v.rr as u16;
    at.sl = v.sl as u16;
}

#[no_mangle]
pub extern "C" fn SpuSetTransferMode(_mode: i32) -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn SpuSetTransferStartAddr(addr: u32) -> u32 {
    if !(0x1000..RAM_SIZE as u32).contains(&addr) {
        return 0;
    }
    spu().transfer_addr = addr & !7;
    addr
}

/// Copia a la RAM de sonido desde la dirección de transferencia. En la consola era DMA y al acabar llamaba al callback;
/// aquí la copia es inmediata y el callback se llama antes de volver.
#[no_mangle]
pub unsafe extern "C" fn SpuWrite(src: *const u8, size: u32) -> u32 {
    let s = spu();
    let a = s.transfer_addr as usize;
    let n = (size as usize).min(RAM_SIZE - a);
    std::ptr::copy_nonoverlapping(src, s.ram.as_mut_ptr().add(a), n);
    if let Some(cb) = s.transfer_cb {
        cb();
    }
    size
}

/// Llena de ceros `size` bytes desde la dirección de transferencia.
#[no_mangle]
pub extern "C" fn SpuWrite0(size: u32) -> u32 {
    let s = spu();
    let a = s.transfer_addr as usize;
    let n = (size as usize).min(RAM_SIZE - a);
    s.ram[a..a + n].fill(0);
    size
}

#[no_mangle]
pub extern "C" fn SpuIsTransferCompleted(_flag: i32) -> i32 {
    1
}

#[no_mangle]
pub extern "C" fn SpuSetTransferCallback(f: Option<extern "C" fn()>) -> Option<extern "C" fn()> {
    std::mem::replace(&mut spu().transfer_cb, f)
}

#[no_mangle]
pub extern "C" fn SpuSetIRQCallback(f: Option<extern "C" fn()>) -> Option<extern "C" fn()> {
    std::mem::replace(&mut spu().irq_cb, f)
}

/// SpuSetIRQ(1) arma la IRQ (y la rearma si ya saltó); SpuSetIRQ(0) la quita.
#[no_mangle]
pub extern "C" fn SpuSetIRQ(on: i32) -> i32 {
    let s = spu();
    s.irq_on = on != 0;
    s.irq_fired = false;
    on
}

#[no_mangle]
pub extern "C" fn SpuSetIRQAddr(addr: u32) -> u32 {
    spu().irq_addr = addr & (RAM_SIZE as u32 - 8);
    addr
}

// ---- libsnd ----
//
// La shell la usa para su banco de efectos (un VAB) y los volúmenes generales; los niveles, solo SsInit y SsQuit. Las
// voces de la shell las toca src/shell/sound.c con libspu directamente.

#[no_mangle]
pub extern "C" fn SsInit() {
    reset();
}

#[no_mangle]
pub extern "C" fn SsQuit() {
    SpuSetKey(0, 0xFF_FFFF);
}

#[no_mangle]
pub extern "C" fn SsEnd() {}

#[no_mangle]
pub extern "C" fn SsStart2() {}

#[no_mangle]
pub extern "C" fn SsSetTickMode(_mode: i32) {}

/// Volumen general, 0 a 127.
#[no_mangle]
pub extern "C" fn SsSetMVol(l: i16, r: i16) {
    SpuSetCommonMasterVolume((l as i32 & 0x7F) << 7, (r as i32 & 0x7F) << 7);
}

#[no_mangle]
pub extern "C" fn SsSetMono() {
    spu().mono = true;
}

#[no_mangle]
pub extern "C" fn SsSetStereo() {
    spu().mono = false;
}

#[no_mangle]
pub extern "C" fn SsSetMute(on: i32) {
    spu().mute = on != 0;
}

/// Volumen de una voz, 0 a 127.
#[no_mangle]
pub extern "C" fn SsUtSetVVol(v: i16, l: i16, r: i16) -> i16 {
    SpuSetVoiceVolume(v as i32, (l as i32 & 0x7F) << 7, (r as i32 & 0x7F) << 7);
    0
}

// La entrada «serie» de libsnd es el audio del CD: su volumen, 0 a 127, es el del CD en la SPU.

#[no_mangle]
pub extern "C" fn SsSetSerialAttr(_s: i8, _attr: i8, _mode: i8) {}

#[no_mangle]
pub extern "C" fn SsSetSerialVol(_s: i8, l: i16, r: i16) {
    SpuSetCommonCDVolume((l as i32 & 0x7F) << 8, (r as i32 & 0x7F) << 8);
}

#[no_mangle]
pub unsafe extern "C" fn SsGetSerialVol(_s: i8, vol: *mut i16) {
    let s = spu();
    *vol = s.cd_vol_l >> 8;
    *vol.add(1) = s.cd_vol_r >> 8;
}

// La reverberación. La shell la enciende (tipo 3, «studio medium», profundidad 40), pero en la consola no le llegaba
// nada: a ella solo van las voces con su bit en SpuSetReverbVoice, que en este juego solo pone libsnd (_SsVmFlush) para
// las que enciende él desde un VAB con modo de reverberación, y el juego enciende todas las suyas con libspu
// (SpuSetKeyOnWithAttr, SpuSetKey); el CD tampoco (SsSetSerialAttr sin SS_REV). Así que no se oía, y aquí no se
// calcula.

#[no_mangle]
pub extern "C" fn SsUtReverbOn() {}

#[no_mangle]
pub extern "C" fn SsUtReverbOff() {}

#[no_mangle]
pub extern "C" fn SsUtSetReverbType(_t: i16) -> i16 {
    0
}

#[no_mangle]
pub extern "C" fn SsUtSetReverbDepth(_l: i16, _r: i16) {}

/// Tamaño del cuerpo (las ondas) de un VAB según la tabla de tamaños de su cabecera (unidades de 8 bytes), que va
/// tras los 32 bytes de cabecera, los 128 programas (16 bytes) y los tonos (512 bytes por programa).
unsafe fn vab_body_size(hdr: *const u8) -> u32 {
    let ps = (hdr.add(0x12) as *const u16).read_unaligned() as usize;
    let tbl = hdr.add(0x820 + ps * 512) as *const u16;
    (0..256).map(|i| tbl.add(i).read_unaligned() as u32 * 8).sum()
}

/// Abre un VAB: le busca una ranura y sitio en la RAM de sonido (desde 0x1010, el primer hueco donde quepa).
/// Devuelve el número de VAB o -1.
#[no_mangle]
pub unsafe extern "C" fn SsVabOpenHead(hdr: *const u8, id: i16) -> i16 {
    let s = spu();
    let size = (vab_body_size(hdr) + 63) & !63;
    let slot = if (0..16).contains(&id) && s.vabs[id as usize].is_none() {
        id as usize
    } else {
        match s.vabs.iter().position(|v| v.is_none()) {
            Some(i) => i,
            None => return -1,
        }
    };
    let mut used: Vec<(u32, u32)> = s.vabs.iter().flatten().copied().collect();
    used.sort();
    let mut addr = 0x1010;
    for (a, n) in used {
        if addr + size <= a {
            break;
        }
        addr = addr.max(a + n);
    }
    if addr + size > RAM_SIZE as u32 {
        return -1;
    }
    s.vabs[slot] = Some((addr, size));
    // El tamaño exacto, para SsVabTransBody.
    VAB_BODY[slot] = vab_body_size(hdr);
    slot as i16
}

static mut VAB_BODY: [u32; 16] = [0; 16];

/// Sube las ondas de un VAB abierto a su sitio. Devuelve su número, o -1.
#[no_mangle]
pub unsafe extern "C" fn SsVabTransBody(body: *const u8, id: i16) -> i16 {
    let Some(Some((addr, _))) = spu().vabs.get(id as usize).copied() else {
        return -1;
    };
    let saved = spu().transfer_cb.take();
    SpuSetTransferStartAddr(addr);
    SpuWrite(body, VAB_BODY[id as usize]);
    spu().transfer_cb = saved;
    id
}

#[no_mangle]
pub extern "C" fn SsVabTransCompleted(_flag: i16) -> i16 {
    1
}

#[no_mangle]
pub extern "C" fn SsUtGetVBaddrInSB(id: i16) -> u32 {
    match spu().vabs.get(id as usize) {
        Some(Some((a, _))) => *a,
        _ => 0,
    }
}

#[no_mangle]
pub extern "C" fn SsVabClose(id: i16) {
    if let Some(v) = spu().vabs.get_mut(id as usize) {
        *v = None;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Un bloque ADPCM con filtro 0 y desplazamiento 12 da los nibbles tal cual (con signo).
    #[test]
    fn decodifica_un_bloque() {
        let s = spu();
        let a = 0x2000;
        s.ram[a] = 12;
        s.ram[a + 1] = 0;
        s.ram[a + 2] = 0x71; // 1, 7
        s.ram[a + 3] = 0x8F; // -1, -8
        s.voices[0].cur = a as u32;
        s.decode_block(0);
        assert_eq!(&s.voices[0].samples[..4], &[1, 7, -1, -8]);
    }

    /// La envolvente del juego (ataque lineal 0, sostenido al máximo) sube enseguida y se libera en 16 muestras.
    #[test]
    fn envolvente() {
        let mut v = Voice::new();
        v.rr = 3;
        v.sl = 0xF;
        v.phase = Phase::Attack;
        for _ in 0..10 {
            v.step_envelope();
        }
        assert_eq!(v.level, 0x7FFF);
        assert_eq!(v.phase, Phase::Sustain);
        v.phase = Phase::Release;
        let mut n = 0;
        while v.phase != Phase::Off {
            v.step_envelope();
            n += 1;
        }
        assert_eq!(n, 16);
    }
}
