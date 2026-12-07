//! Salida de sonido: waveOut de Windows (winmm), 44 100 Hz, estéreo, 16 bits.
//!
//! La SPU mezcla en el hilo del juego lo que toca por el reloj (`psx::spu::pump`) y lo entrega aquí. Sin callbacks ni hilos: cada entrega mira qué búferes ya ha tocado la tarjeta, los recicla y encola el nuevo.
//! El reloj del PC y el de la tarjeta no van exactamente a la par: si la cola se vacía se rellena con silencio, y si
//! crece de más se tira lo nuevo.

use std::ptr::null_mut;

pub const RATE: u32 = 44_100;

#[repr(C, packed)]
struct WaveFormatEx {
    format_tag: u16,
    channels: u16,
    samples_per_sec: u32,
    avg_bytes_per_sec: u32,
    block_align: u16,
    bits_per_sample: u16,
    cb_size: u16,
}

#[repr(C)]
struct WaveHdr {
    data: *mut u8,
    buffer_length: u32,
    bytes_recorded: u32,
    user: usize,
    flags: u32,
    loops: u32,
    next: *mut WaveHdr,
    reserved: usize,
}

const WAVE_MAPPER: u32 = 0xFFFF_FFFF;
const WHDR_DONE: u32 = 1;

#[link(name = "winmm")]
extern "system" {
    fn waveOutOpen(h: *mut usize, dev: u32, fmt: *const WaveFormatEx, cb: usize, inst: usize, flags: u32) -> u32;
    fn waveOutPrepareHeader(h: usize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveOutUnprepareHeader(h: usize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveOutWrite(h: usize, hdr: *mut WaveHdr, size: u32) -> u32;
}

/// Un búfer encolado: la cabecera apunta a `data`, así que los dos viven juntos en el montón y no se mueven.
struct Buf {
    hdr: WaveHdr,
    data: Vec<i16>,
}

struct Out {
    dev: usize,
    queued: Vec<Box<Buf>>,
    free: Vec<Box<Buf>>,
}

/// Silencio que se encola al empezar y cuando la cola se vacía (50 ms, en muestras por canal): el margen contra los
/// tirones del temporizador.
const PRIME: usize = RATE as usize / 20;
/// Más que esto en cola (150 ms) y lo nuevo se tira.
const MAX_QUEUED: usize = RATE as usize * 3 / 20;

static mut OUT: Option<Out> = None;
/// La última muestra entregada (izquierda, derecha), para apagar el sonido suave (`fade_out`).
static mut LAST: (i16, i16) = (0, 0);

/// Con MOH_PCM=ruta, la mezcla también se escribe ahí (PCM crudo, 44 100 Hz, estéreo, 16 bits), para las pruebas.
static mut DUMP: Option<std::fs::File> = None;

/// Abre el dispositivo de sonido por defecto. Sin él (o con MOH_NOSOUND) el juego sigue, mudo.
pub fn init() {
    if let Some(p) = std::env::var_os("MOH_PCM") {
        unsafe { DUMP = std::fs::File::create(p).ok() };
    }
    if std::env::var_os("MOH_NOSOUND").is_some() {
        crate::log!("sonido desactivado (MOH_NOSOUND)");
        return;
    }
    let fmt = WaveFormatEx {
        format_tag: 1, // PCM
        channels: 2,
        samples_per_sec: RATE,
        avg_bytes_per_sec: RATE * 4,
        block_align: 4,
        bits_per_sample: 16,
        cb_size: 0,
    };
    let mut dev = 0usize;
    let r = unsafe { waveOutOpen(&mut dev, WAVE_MAPPER, &fmt, 0, 0, 0) };
    if r != 0 {
        crate::log!("waveOutOpen falló ({r}): sin sonido");
        return;
    }
    unsafe {
        OUT = Some(Out { dev, queued: Vec::new(), free: Vec::new() });
    }
}

impl Out {
    /// Devuelve a la reserva los búferes que la tarjeta ya ha tocado (salen en orden).
    fn reclaim(&mut self) {
        while let Some(b) = self.queued.first() {
            if b.hdr.flags & WHDR_DONE == 0 {
                break;
            }
            let mut b = self.queued.remove(0);
            unsafe { waveOutUnprepareHeader(self.dev, &mut b.hdr, size_of::<WaveHdr>() as u32) };
            self.free.push(b);
        }
    }

    fn write(&mut self, samples: &[i16]) {
        let mut b = self.free.pop().unwrap_or_else(|| {
            Box::new(Buf {
                hdr: WaveHdr {
                    data: null_mut(),
                    buffer_length: 0,
                    bytes_recorded: 0,
                    user: 0,
                    flags: 0,
                    loops: 0,
                    next: null_mut(),
                    reserved: 0,
                },
                data: Vec::new(),
            })
        });
        b.data.clear();
        b.data.extend_from_slice(samples);
        b.hdr.data = b.data.as_mut_ptr() as *mut u8;
        b.hdr.buffer_length = (b.data.len() * 2) as u32;
        b.hdr.flags = 0;
        unsafe {
            let sz = size_of::<WaveHdr>() as u32;
            if waveOutPrepareHeader(self.dev, &mut b.hdr, sz) != 0 || waveOutWrite(self.dev, &mut b.hdr, sz) != 0 {
                self.free.push(b);
                return;
            }
        }
        self.queued.push(b);
    }
}

/// Entrega muestras intercaladas (izquierda, derecha).
pub fn submit(samples: &[i16]) {
    if let Some(f) = unsafe { (*std::ptr::addr_of_mut!(DUMP)).as_mut() } {
        use std::io::Write;
        let bytes = unsafe { std::slice::from_raw_parts(samples.as_ptr() as *const u8, samples.len() * 2) };
        let _ = f.write_all(bytes);
    }
    if samples.len() >= 2 {
        unsafe { LAST = (samples[samples.len() - 2], samples[samples.len() - 1]) };
    }
    let Some(out) = (unsafe { (*std::ptr::addr_of_mut!(OUT)).as_mut() }) else {
        return;
    };
    out.reclaim();
    let queued: usize = out.queued.iter().map(|b| b.data.len() / 2).sum();
    if queued >= MAX_QUEUED {
        return;
    }
    if out.queued.is_empty() {
        out.write(&vec![0i16; PRIME * 2]);
    }
    out.write(samples);
}

/// El juego se ha parado (esperando al otro PC en red): tras lo que queda en cola, el sonido baja a cero en 5 ms en vez
/// de cortarse de golpe, que suena a chasquido.
pub fn fade_out() {
    let (l, r) = unsafe { LAST };
    if (l, r) == (0, 0) {
        return;
    }
    let n = RATE as usize / 200;
    let mut ramp = Vec::with_capacity(n * 2);
    for i in 0..n {
        let k = (n - 1 - i) as i32;
        ramp.push((l as i32 * k / n as i32) as i16);
        ramp.push((r as i32 * k / n as i32) as i16);
    }
    if let Some(out) = unsafe { (*std::ptr::addr_of_mut!(OUT)).as_mut() } {
        out.reclaim();
        out.write(&ramp);
    }
    unsafe { LAST = (0, 0) };
}
