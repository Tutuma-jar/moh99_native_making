//! La lectura continua del CD para los vídeos (`DsRead2` y el anillo `St*` de libcd) y su audio XA.
//!
//! Un `.STR` intercala sectores de vídeo (cada uno con una cabecera `StHEADER` y un trozo del fotograma) y de audio
//! XA (ADPCM de 4 bits que el CD reproducía por su cuenta). En la consola, `DsRead2` dejaba el lector leyendo sin
//! parar: libcd juntaba los sectores de vídeo en el anillo y `StGetNext` daba el siguiente fotograma entero; el audio
//! iba del CD a la SPU. El ritmo lo ponía el CD: 75 sectores por segundo, o 150 a doble velocidad.
//!
//! Aquí los sectores se leen de la imagen al mismo ritmo, por el reloj del juego (clock.rs): `advance` (desde la mezcla de la SPU y desde
//! `StGetNext`) lee los que ya tendrían que haber llegado, junta los fotogramas y pasa el audio decodificado a la SPU.
//! Así el vídeo y el audio van a la par, como en la consola.
//!
//! En la consola el audio XA sonaba casi en cuanto se leía; aquí pasa antes por la cola del CD en la SPU y por la de la
//! tarjeta de sonido (unos 100-150 ms). Para que se vea y se oiga a la vez, cada fotograma se le da al juego cuando
//! suena el audio que llegó con él (`Frame::due`). Con MOH_AVLOG, moh.log apunta ese retraso en cada fotograma.
//!
//! El retraso de la tarjeta de sonido se toma fijo (`AUDIO_LATENCY`, lo que suele tener en cola) y no el que tenga en
//! ese momento: así el juego recibe cada fotograma en el mismo retrazado cada vez que se ve el vídeo.

use super::cd::{read_raw, RAW};
use std::collections::VecDeque;
use crate::clock;
use std::time::Duration;

/// Un fotograma completo: la cabecera de su primer sector y sus datos seguidos.
#[derive(Clone)]
struct Frame {
    /// Su hueco en `POOL`: la cabecera en los 32 primeros bytes y los datos detrás.
    slot: usize,
    /// Cuándo (en el reloj del juego) suena el audio que llegó a la vez que él: antes, `StGetNext` no lo da.
    due: u64,
}

/// Bytes de fotograma por sector (2048 menos la cabecera).
const PAYLOAD: usize = 2016;
/// Fotogramas que caben en el anillo; si llegan más sin que el juego los recoja, se pierden (como en la consola).
const MAX_FRAMES: usize = 8;
/// Sectores seguidos sin vídeo para dar el flujo por acabado (pasado el final del archivo).
const MAX_IDLE: u32 = 300;
/// Lo que tarda en oírse lo que se entrega a la tarjeta de sonido: lo que suele tener en cola (audio.rs mantiene
/// entre 50 y 150 ms).
const AUDIO_LATENCY: Duration = Duration::from_millis(100);
/// Paso del reloj mientras `StGetNext` espera un fotograma.
const WAIT_STEP: u64 = clock::RATE / 500;

#[derive(Clone)]
struct Stream {
    active: bool,
    start_lba: u32,
    /// Hora del reloj del juego a la que empezó la lectura.
    start: u64,
    /// Sectores por segundo.
    rate: u32,
    read: u32,
    idle: u32,
    /// El fotograma que se está juntando: su número, cabecera, datos y sectores que ya tiene.
    building: Option<(u32, [u8; 32], Vec<u8>, u32)>,
    ready: VecDeque<Frame>,
    taken: Vec<Frame>,
    /// Las dos últimas muestras de cada canal (el filtro ADPCM sigue con ellas en el sector siguiente).
    hist: [[i32; 2]; 2],
    xa: Vec<(i16, i16)>,
}

static mut STREAM: Option<Stream> = None;

/// Para los savestates (savestate.rs): el flujo y, si está en marcha, los fotogramas que esperan en `POOL`.
pub struct Snap(Option<Stream>, Option<Box<[[u8; SLOT]; MAX_FRAMES]>>);

pub fn save() -> Snap {
    unsafe {
        let st = (*std::ptr::addr_of!(STREAM)).clone();
        let pool = st.as_ref().filter(|s| s.active).map(|_| {
            let mut b: Box<[[u8; SLOT]; MAX_FRAMES]> = vec![[0u8; SLOT]; MAX_FRAMES].into_boxed_slice().try_into().unwrap();
            b.copy_from_slice(&(*std::ptr::addr_of!(POOL)).0);
            b
        });
        Snap(st, pool)
    }
}

pub fn load(s: &Snap) {
    unsafe {
        *std::ptr::addr_of_mut!(STREAM) = s.0.clone();
        if let Some(p) = &s.1 {
            (*std::ptr::addr_of_mut!(POOL)).0.copy_from_slice(&p[..]);
        }
    }
}

/// Bytes de cada hueco de `POOL`.
const SLOT: usize = 256 * 1024;
const SLOT_MARGIN: usize = 1024;
/// Donde esperan los fotogramas que ya están enteros. Es memoria fija (no del montón) porque el juego guarda los
/// punteros que le da `StGetNext`, y así valen lo mismo en cada ejecución (replay.rs compara la memoria del juego).
#[repr(C, align(16))]
struct Pool([[u8; SLOT]; MAX_FRAMES]);
static mut POOL: Pool = Pool([[0; SLOT]; MAX_FRAMES]);

fn slot_ptr(i: usize) -> *mut u8 {
    unsafe { (*std::ptr::addr_of_mut!(POOL)).0[i].as_mut_ptr() }
}

fn st() -> &'static mut Stream {
    unsafe {
        (*std::ptr::addr_of_mut!(STREAM)).get_or_insert_with(|| Stream {
            active: false,
            start_lba: 0,
            start: 0,
            rate: 150,
            read: 0,
            idle: 0,
            building: None,
            ready: VecDeque::new(),
            taken: Vec::new(),
            hist: [[0; 2]; 2],
            xa: Vec::new(),
        })
    }
}

/// Lee los sectores que ya tendrían que haber llegado.
pub fn advance() {
    let s = st();
    if !s.active {
        return;
    }
    let due = ((clock::now() - s.start) * s.rate as u64 / clock::RATE) as u32;
    let mut raw = [0u8; RAW as usize];
    while s.active && s.read < due {
        let lba = s.start_lba + s.read;
        s.read += 1;
        if !read_raw(lba, &mut raw) {
            s.active = false;
            break;
        }
        s.sector(&raw);
    }
}

impl Stream {
    fn sector(&mut self, raw: &[u8; RAW as usize]) {
        let submode = raw[18];
        if submode & 0x04 != 0 {
            self.xa_sector(raw);
            return;
        }
        let d = &raw[24..24 + 2048];
        if d[0..4] != [0x60, 0x01, 0x01, 0x80] {
            self.idle += 1;
            if self.idle >= MAX_IDLE {
                self.active = false;
            }
            return;
        }
        self.idle = 0;
        let u16at = |o: usize| u16::from_le_bytes([d[o], d[o + 1]]) as u32;
        let (sec, n) = (u16at(4), u16at(6).max(1));
        let frame = u16at(8) | u16at(10) << 16;
        if self.building.as_ref().is_none_or(|b| b.0 != frame) {
            let mut hdr = [0u8; 32];
            hdr.copy_from_slice(&d[..32]);
            self.building = Some((frame, hdr, vec![0; n as usize * PAYLOAD], 0));
        }
        let b = self.building.as_mut().unwrap();
        if sec < n {
            let o = sec as usize * PAYLOAD;
            b.2[o..o + PAYLOAD].copy_from_slice(&d[32..]);
            if sec == 0 {
                b.1.copy_from_slice(&d[..32]);
            }
            b.3 += 1;
        }
        if b.3 >= n {
            let (_, hdr, mut data, _) = self.building.take().unwrap();
            let delay = AUDIO_LATENCY + crate::psx::spu::cd_latency();
            if std::env::var_os("MOH_AVLOG").is_some() {
                let n = u32::from_le_bytes(hdr[8..12].try_into().unwrap());
                crate::log!("vídeo: fotograma {n} listo; su audio suena dentro de {} ms", delay.as_millis());
            }
            let used = |i: usize| self.ready.iter().chain(&self.taken).any(|f| f.slot == i);
            if data.len() + 32 + SLOT_MARGIN > SLOT {
                crate::log!("vídeo: fotograma de {} bytes, no cabe", data.len());
            } else if let Some(slot) = (0..MAX_FRAMES).find(|&i| !used(i)) {
                // Margen al final: DecDCTvlc puede leer algo más allá de los datos.
                data.resize(data.len() + SLOT_MARGIN, 0);
                let p = slot_ptr(slot);
                unsafe {
                    std::ptr::copy_nonoverlapping(hdr.as_ptr(), p, 32);
                    std::ptr::copy_nonoverlapping(data.as_ptr(), p.add(32), data.len());
                }
                self.ready.push_back(Frame { slot, due: clock::now() + clock::samples(delay) });
            } else if std::env::var_os("MOH_AVLOG").is_some() {
                crate::log!("vídeo: fotograma perdido (el juego no recoge)");
            }
        }
    }

    /// Un sector de audio XA: 18 grupos de 128 bytes, cada uno con 8 unidades de 28 muestras de 4 bits (en estéreo,
    /// las pares son el canal izquierdo y las impares el derecho).
    fn xa_sector(&mut self, raw: &[u8; RAW as usize]) {
        const POS: [i32; 4] = [0, 60, 115, 98];
        const NEG: [i32; 4] = [0, 0, -52, -55];
        let coding = raw[19];
        let stereo = coding & 3 == 1;
        let rate = if (coding >> 2) & 3 == 1 { 18_900 } else { 37_800 };
        if (coding >> 4) & 3 != 0 {
            crate::psx::stub_called("audio XA de 8 bits");
            return;
        }
        self.xa.clear();
        let mut units = [[0i16; 28]; 8];
        for g in 0..18 {
            let grp = &raw[24 + g * 128..24 + (g + 1) * 128];
            for (u, unit) in units.iter_mut().enumerate() {
                let param = grp[4 + u];
                let shift = match param & 0xF {
                    s if s > 12 => 9,
                    s => s,
                } as i32;
                let f = ((param >> 4) & 3) as usize;
                let h = &mut self.hist[if stereo { u & 1 } else { 0 }];
                for (i, out) in unit.iter_mut().enumerate() {
                    let nib = (grp[16 + i * 4 + u / 2] >> ((u & 1) * 4)) & 0xF;
                    let t = ((((nib as u16) << 12) as i16) as i32) >> shift;
                    let v = (t + ((h[0] * POS[f] + h[1] * NEG[f] + 32) >> 6)).clamp(-0x8000, 0x7FFF);
                    h[1] = h[0];
                    h[0] = v;
                    *out = v as i16;
                }
            }
            if stereo {
                for p in 0..4 {
                    for i in 0..28 {
                        self.xa.push((units[p * 2][i], units[p * 2 + 1][i]));
                    }
                }
            } else {
                for unit in &units {
                    self.xa.extend(unit.iter().map(|&v| (v, v)));
                }
            }
        }
        crate::psx::spu::cd_push(&self.xa, rate);
    }
}

/// Corta la lectura continua (pausa o parada del CD, o el anillo quitado).
pub fn stop() {
    let s = st();
    s.active = false;
    s.building = None;
    s.ready.clear();
    crate::psx::spu::cd_clear();
}

/// `DsRead2(pos, modo)`: empieza la lectura continua en `pos`; el bit 0x80 del modo (CdlModeSpeed), a doble velocidad.
#[no_mangle]
pub unsafe extern "C" fn DsRead2(pos: *const u8, mode: i32) -> i32 {
    let lba = super::cd::DsPosToInt(pos);
    if lba < 0 {
        return 0;
    }
    stop();
    let s = st();
    s.active = true;
    s.start_lba = lba as u32;
    s.start = clock::now();
    s.rate = if mode & 0x80 != 0 { 150 } else { 75 };
    s.read = 0;
    s.idle = 0;
    s.hist = [[0; 2]; 2];
    1
}

/// `StSetRing(búfer, sectores)`: el anillo donde libcd juntaba los sectores. Aquí los fotogramas van en memoria propia.
#[no_mangle]
pub extern "C" fn StSetRing(_buf: *mut u8, _size: u32) {
    let s = st();
    s.ready.clear();
    s.taken.clear();
}

#[no_mangle]
pub extern "C" fn StUnSetRing() {
    stop();
    st().taken.clear();
}

/// `StSetStream(modo24, primero, último, func1, func2)`: el juego pide todos los fotogramas y sin callbacks.
#[no_mangle]
pub extern "C" fn StSetStream(_mode: u32, _start: u32, _end: u32, _f1: usize, _f2: usize) {}

/// `StGetNext(&datos, &cabecera)`: el siguiente fotograma entero (0), o 1 si no hay. Si la lectura sigue y el
/// fotograma aún no ha llegado (o su audio aún no suena), espera: el juego lo esperaba dando vueltas.
#[no_mangle]
pub unsafe extern "C" fn StGetNext(addr: *mut *mut u8, hdr: *mut *mut u8) -> i32 {
    loop {
        crate::psx::spu::pump();
        let s = st();
        if s.ready.front().is_some_and(|f| f.due <= clock::now()) {
            let f = s.ready.pop_front().unwrap();
            if std::env::var_os("MOH_AVLOG").is_some() {
                let n = (slot_ptr(f.slot).add(8) as *const u32).read_unaligned();
                crate::log!("vídeo: fotograma {n} al juego, {} ms tarde", (clock::now() - f.due) * 1000 / clock::RATE);
            }
            *addr = slot_ptr(f.slot).add(32);
            *hdr = slot_ptr(f.slot);
            s.taken.push(f);
            return 0;
        }
        if !s.active && s.ready.is_empty() {
            return 1;
        }
        clock::advance(WAIT_STEP);
    }
}

/// `StFreeRing(datos)`: el juego ya no necesita el fotograma.
#[no_mangle]
pub extern "C" fn StFreeRing(addr: *mut u8) -> i32 {
    let s = st();
    s.taken.retain(|f| unsafe { slot_ptr(f.slot).add(32) } != addr);
    0
}

/// `StCdInterrupt`: en la consola se llamaba desde el callback del MDEC en los vídeos de 24 bits. Nada.
#[no_mangle]
pub extern "C" fn StCdInterrupt() {}

// `StCdIntrFlag`, que lee el C, lo pone moh.exe (build.rs, EXE_DATA).
