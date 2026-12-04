//! libpress: el descompresor de vídeo (MDEC) y la decodificación de los fotogramas de los `.STR`.
//!
//! Un fotograma de un `.STR` (versión 2) es una cabecera de 8 bytes y un flujo de bits con códigos de Huffman (los de
//! los coeficientes DCT de MPEG-1). `DecDCTvlc` lo pasa a los códigos de longitud de carrera que entendía el MDEC; el
//! MDEC (`DecDCTin` / `DecDCTout`) los descuantiza, hace la IDCT de cada bloque de 8×8 y convierte cada macrobloque de
//! 16×16 de YCbCr a RGB. En la consola el MDEC trabajaba por DMA y avisaba por interrupción al acabar cada franja; aquí
//! `DecDCTin` descomprime el fotograma entero de una vez y `DecDCTout` copia la franja y llama al callback antes de
//! volver.

use std::sync::OnceLock;

/// Tabla de cuantización que sube MDEC_reset (`MDEC_quant` de SHELL), en orden zigzag.
const QUANT: [u8; 64] = [
    0x02, 0x10, 0x10, 0x13, 0x10, 0x13, 0x16, 0x16, 0x16, 0x16, 0x16, 0x16, 0x1A, 0x18, 0x1A, 0x1B,
    0x1B, 0x1B, 0x1A, 0x1A, 0x1A, 0x1A, 0x1B, 0x1B, 0x1B, 0x1D, 0x1D, 0x1D, 0x22, 0x22, 0x22, 0x1D,
    0x1D, 0x1D, 0x1B, 0x1B, 0x1D, 0x1D, 0x20, 0x20, 0x22, 0x22, 0x25, 0x26, 0x25, 0x23, 0x23, 0x22,
    0x23, 0x26, 0x26, 0x28, 0x28, 0x28, 0x30, 0x30, 0x2E, 0x2E, 0x38, 0x38, 0x3A, 0x45, 0x45, 0x53,
];

/// Posición en el bloque (fila × 8 + columna) del coeficiente k-ésimo en zigzag.
const ZIGZAG: [usize; 64] = [
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
    28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54,
    47, 55, 62, 63,
];

// ---- DecDCTvlc: flujo de bits → códigos del MDEC ----

/// Los códigos de los coeficientes AC (tabla B.14 de MPEG-1, sin el bit de signo): (bits, carrera, nivel).
const AC_CODES: &[(&str, u8, u8)] = &[
    ("11", 0, 1), ("011", 1, 1), ("0100", 0, 2), ("0101", 2, 1), ("00101", 0, 3), ("00111", 3, 1),
    ("00110", 4, 1), ("000110", 1, 2), ("000111", 5, 1), ("000101", 6, 1), ("000100", 7, 1),
    ("0000110", 0, 4), ("0000100", 2, 2), ("0000111", 8, 1), ("0000101", 9, 1),
    ("00100110", 0, 5), ("00100001", 0, 6), ("00100101", 1, 3), ("00100100", 3, 2), ("00100111", 10, 1),
    ("00100011", 11, 1), ("00100010", 12, 1), ("00100000", 13, 1),
    ("0000001010", 0, 7), ("0000001100", 1, 4), ("0000001011", 2, 3), ("0000001111", 4, 2), ("0000001001", 5, 2),
    ("0000001110", 14, 1), ("0000001101", 15, 1), ("0000001000", 16, 1),
    ("000000011101", 0, 8), ("000000011000", 0, 9), ("000000010011", 0, 10), ("000000010000", 0, 11),
    ("000000011011", 1, 5), ("000000010100", 2, 4), ("000000011100", 3, 3), ("000000010010", 4, 3),
    ("000000011110", 6, 2), ("000000010101", 7, 2), ("000000010001", 8, 2), ("000000011111", 17, 1),
    ("000000011010", 18, 1), ("000000011001", 19, 1), ("000000010111", 20, 1), ("000000010110", 21, 1),
    ("0000000011010", 0, 12), ("0000000011001", 0, 13), ("0000000011000", 0, 14), ("0000000010111", 0, 15),
    ("0000000010110", 1, 6), ("0000000010101", 1, 7), ("0000000010100", 2, 5), ("0000000010011", 3, 4),
    ("0000000010010", 5, 3), ("0000000010001", 9, 2), ("0000000010000", 10, 2), ("0000000011111", 22, 1),
    ("0000000011110", 23, 1), ("0000000011101", 24, 1), ("0000000011100", 25, 1), ("0000000011011", 26, 1),
    ("00000000011111", 0, 16), ("00000000011110", 0, 17), ("00000000011101", 0, 18), ("00000000011100", 0, 19),
    ("00000000011011", 0, 20), ("00000000011010", 0, 21), ("00000000011001", 0, 22), ("00000000011000", 0, 23),
    ("00000000010111", 0, 24), ("00000000010110", 0, 25), ("00000000010101", 0, 26), ("00000000010100", 0, 27),
    ("00000000010011", 0, 28), ("00000000010010", 0, 29), ("00000000010001", 0, 30), ("00000000010000", 0, 31),
    ("000000000011000", 0, 32), ("000000000010111", 0, 33), ("000000000010110", 0, 34), ("000000000010101", 0, 35),
    ("000000000010100", 0, 36), ("000000000010011", 0, 37), ("000000000010010", 0, 38), ("000000000010001", 0, 39),
    ("000000000010000", 0, 40), ("000000000011111", 1, 8), ("000000000011110", 1, 9), ("000000000011101", 1, 10),
    ("000000000011100", 1, 11), ("000000000011011", 1, 12), ("000000000011010", 1, 13), ("000000000011001", 1, 14),
    ("0000000000010011", 1, 15), ("0000000000010010", 1, 16), ("0000000000010001", 1, 17),
    ("0000000000010000", 1, 18), ("0000000000010100", 6, 3), ("0000000000011010", 11, 2),
    ("0000000000011001", 12, 2), ("0000000000011000", 13, 2), ("0000000000010111", 14, 2),
    ("0000000000010110", 15, 2), ("0000000000010101", 16, 2), ("0000000000011111", 27, 1),
    ("0000000000011110", 28, 1), ("0000000000011101", 29, 1), ("0000000000011100", 30, 1),
    ("0000000000011011", 31, 1),
];

const EOB: u32 = 0xFE;
const ESCAPE: u32 = 0xFF;

/// Tabla de búsqueda por los 16 bits siguientes: longitud del código (0 si no es válido), carrera y nivel; carrera
/// `EOB` para el fin de bloque ("10") y `ESCAPE` para el escape ("000001").
fn vlc_table() -> &'static [(u8, u8, u8)] {
    static T: OnceLock<Vec<(u8, u8, u8)>> = OnceLock::new();
    T.get_or_init(|| {
        let mut t = vec![(0u8, 0u8, 0u8); 1 << 16];
        let mut put = |code: &str, run: u32, level: u8| {
            let len = code.len();
            let bits = u32::from_str_radix(code, 2).unwrap();
            let base = (bits << (16 - len)) as usize;
            for e in t.iter_mut().skip(base).take(1 << (16 - len)) {
                *e = (len as u8, run as u8, level);
            }
        };
        put("10", EOB, 0);
        put("000001", ESCAPE, 0);
        for &(code, run, level) in AC_CODES {
            put(code, run as u32, level);
        }
        t
    })
}

/// Lee bits del flujo: palabras de 16 bits en little endian, cada una desde su bit más alto.
struct Bits<'a> {
    data: &'a [u8],
    pos: usize,
    acc: u64,
    n: u32,
}

impl Bits<'_> {
    fn fill(&mut self) {
        while self.n <= 48 {
            let w = if self.pos + 1 < self.data.len() {
                u16::from_le_bytes([self.data[self.pos], self.data[self.pos + 1]])
            } else {
                0
            };
            self.pos += 2;
            self.acc |= (w as u64) << (48 - self.n);
            self.n += 16;
        }
    }
    fn peek(&mut self, n: u32) -> u32 {
        self.fill();
        (self.acc >> (64 - n)) as u32
    }
    fn skip(&mut self, n: u32) {
        self.acc <<= n;
        self.n -= n;
    }
    fn get(&mut self, n: u32) -> u32 {
        let v = self.peek(n);
        self.skip(n);
        v
    }
}

static mut VLC_SIZE: u32 = 0;
static mut WARNED_VERSION: bool = false;

/// `DecDCTvlcSize(n)`: tope de palabras por llamada de DecDCTvlc (0, sin tope). Aquí todo va de una vez; se guarda y
/// se devuelve el anterior.
#[no_mangle]
pub extern "C" fn DecDCTvlcSize(n: u32) -> u32 {
    unsafe { std::mem::replace(&mut *std::ptr::addr_of_mut!(VLC_SIZE), n) }
}

/// `DecDCTvlc(bs, buf)`: pasa un fotograma del `.STR` a la entrada del MDEC: una palabra de orden (nº de palabras que
/// siguen y 0x3800) y los códigos de 16 bits (por bloque: escala y coeficiente DC, carrera y nivel de cada AC, y
/// 0xFE00 al final). Devuelve 0 (acabado).
#[no_mangle]
pub unsafe extern "C" fn DecDCTvlc(bs: *const u8, buf: *mut u32) -> i32 {
    let count = (bs as *const u16).read_unaligned() as usize; // palabras de 32 bits de códigos
    let qscale = (bs.add(4) as *const u16).read_unaligned() as u32;
    let version = (bs.add(6) as *const u16).read_unaligned();
    if version != 2 && !WARNED_VERSION {
        WARNED_VERSION = true;
        crate::log!("mdec: fotograma de versión {version}; solo se sabe la 2");
    }
    *buf = count as u32 | 0x3800_0000;
    let out = buf.add(1) as *mut u16;
    let total = count * 2;
    // El flujo no dice cuánto ocupa: lo que dé de sí la cuenta de códigos.
    let data = std::slice::from_raw_parts(bs.add(8), total * 4 + 64);
    let mut b = Bits { data, pos: 0, acc: 0, n: 0 };
    let t = vlc_table();
    let mut i = 0;
    let push = |v: u16, i: &mut usize| {
        if *i < total {
            *out.add(*i) = v;
        }
        *i += 1;
    };
    'blocks: while i < total {
        // Coeficiente DC: 10 bits con signo, con la escala del fotograma.
        let dc = b.get(10);
        push(((qscale << 10) | dc) as u16, &mut i);
        loop {
            if i >= total {
                break 'blocks;
            }
            let (len, run, level) = t[b.peek(16) as usize];
            if len == 0 {
                // Código imposible: el fotograma está mal; se cierra el bloque y se acaba.
                push(0xFE00, &mut i);
                break 'blocks;
            }
            b.skip(len as u32);
            match run as u32 {
                EOB => {
                    push(0xFE00, &mut i);
                    break;
                }
                ESCAPE => {
                    let v = b.get(16);
                    push(v as u16, &mut i);
                }
                _ => {
                    let neg = b.get(1) != 0;
                    let l = if neg { -(level as i32) } else { level as i32 };
                    push((((run as u32) << 10) | (l as u32 & 0x3FF)) as u16, &mut i);
                }
            }
        }
    }
    while i < total {
        push(0xFE00, &mut i);
    }
    0
}

// ---- El MDEC ----

struct Mdec {
    /// El fotograma descomprimido, en el orden en que sale del MDEC: macrobloques de 16×16 de arriba abajo y de
    /// izquierda a derecha, cada uno por filas.
    pixels: Vec<u16>,
    out_pos: usize,
    callback: Option<extern "C" fn()>,
    in_callback: bool,
    pending: Option<(*mut u16, usize)>,
}

static mut MDEC: Mdec = Mdec { pixels: Vec::new(), out_pos: 0, callback: None, in_callback: false, pending: None };

fn mdec() -> &'static mut Mdec {
    unsafe { &mut *std::ptr::addr_of_mut!(MDEC) }
}

/// Coseno de la IDCT: `C(u) / 2 · cos((2x + 1) u π / 16)`.
fn idct_table() -> &'static [[f32; 8]; 8] {
    static T: OnceLock<[[f32; 8]; 8]> = OnceLock::new();
    T.get_or_init(|| {
        let mut t = [[0f32; 8]; 8];
        for (x, row) in t.iter_mut().enumerate() {
            for (u, c) in row.iter_mut().enumerate() {
                let cu = if u == 0 { std::f32::consts::FRAC_1_SQRT_2 } else { 1.0 };
                *c = cu / 2.0 * (((2 * x + 1) as f32) * u as f32 * std::f32::consts::PI / 16.0).cos();
            }
        }
        t
    })
}

/// Un bloque: códigos → coeficientes descuantizados → IDCT. Devuelve el bloque (−128..127) y cuántos códigos leyó.
fn decode_block(codes: &[u16], out: &mut [i32; 64]) -> usize {
    let mut i = 0;
    let next = |i: &mut usize| -> u16 {
        let v = codes.get(*i).copied().unwrap_or(0xFE00);
        *i += 1;
        v
    };
    let mut n = next(&mut i);
    while n == 0xFE00 && i < codes.len() {
        n = next(&mut i);
    }
    let sext = |v: u16| (((v & 0x3FF) << 6) as i16 >> 6) as i32;
    let q = (n >> 10) as i32;
    let mut coef = [0f32; 64];
    let mut k = 0usize;
    let mut val = sext(n) * QUANT[0] as i32;
    loop {
        if q == 0 {
            val = sext(n) * 2;
        }
        val = val.clamp(-0x400, 0x3FF);
        coef[ZIGZAG[k]] = val as f32;
        n = next(&mut i);
        if n == 0xFE00 {
            break;
        }
        k += (n >> 10) as usize + 1;
        if k > 63 {
            break;
        }
        val = (sext(n) * QUANT[k] as i32 * q + 4) / 8;
    }
    let t = idct_table();
    let mut tmp = [0f32; 64];
    for v in 0..8 {
        for x in 0..8 {
            tmp[v * 8 + x] = (0..8).map(|u| t[x][u] * coef[v * 8 + u]).sum();
        }
    }
    for y in 0..8 {
        for x in 0..8 {
            let s: f32 = (0..8).map(|v| t[y][v] * tmp[v * 8 + x]).sum();
            out[y * 8 + x] = (s.round() as i32).clamp(-128, 127);
        }
    }
    i
}

/// Descomprime todos los macrobloques de los códigos (Cr, Cb y las cuatro Y de cada uno) a píxeles de 15 bits.
fn decode_frame(codes: &[u16], stp: bool, pixels: &mut Vec<u16>) {
    pixels.clear();
    let mut pos = 0;
    let mut blk = [[0i32; 64]; 6];
    let stp = if stp { 0x8000 } else { 0 };
    while codes.len() - pos >= 12 {
        for b in blk.iter_mut() {
            pos += decode_block(&codes[pos.min(codes.len())..], b);
        }
        if pos > codes.len() {
            break;
        }
        let [cr, cb, y1, y2, y3, y4] = &blk;
        for y in 0..16 {
            for x in 0..16 {
                let yb = match (x >= 8, y >= 8) {
                    (false, false) => y1,
                    (true, false) => y2,
                    (false, true) => y3,
                    (true, true) => y4,
                };
                let l = yb[(y & 7) * 8 + (x & 7)] as f32;
                let c = (y / 2) * 8 + x / 2;
                let (r, b) = (cr[c] as f32, cb[c] as f32);
                let ch = |v: f32| (((v.round() as i32).clamp(-128, 127) + 128) >> 3) as u16;
                let rr = ch(l + 1.402 * r);
                let gg = ch(l - 0.3437 * b - 0.7143 * r);
                let bb = ch(l + 1.772 * b);
                pixels.push(rr | gg << 5 | bb << 10 | stp);
            }
        }
    }
}

/// `DecDCTReset(modo)`: con 0, también quita el callback.
#[no_mangle]
pub extern "C" fn DecDCTReset(mode: i32) {
    let m = mdec();
    if mode == 0 {
        m.callback = None;
    }
    m.pixels.clear();
    m.out_pos = 0;
    m.pending = None;
}

/// `DecDCTin(buf, modo)`: modo bit 0, 24 bits; bit 1, el bit STP en cada píxel de 15 bits. Descomprime el fotograma.
#[no_mangle]
pub unsafe extern "C" fn DecDCTin(buf: *mut u32, mode: i32) {
    if mode & 1 != 0 {
        crate::psx::stub_called("DecDCTin en 24 bits");
    }
    let words = (*buf & 0xFFFF) as usize;
    let codes = std::slice::from_raw_parts(buf.add(1) as *const u16, words * 2);
    let m = mdec();
    decode_frame(codes, mode & 2 != 0, &mut m.pixels);
    m.out_pos = 0;
}

/// `DecDCTout(buf, palabras)`: la siguiente franja del fotograma (dos píxeles por palabra) a `buf`; al acabar, el
/// callback. Si es el propio callback el que pide la franja siguiente, se apunta y la sirve el DecDCTout de fuera
/// cuando el callback vuelve, para no anidar.
#[no_mangle]
pub unsafe extern "C" fn DecDCTout(buf: *mut u16, words: i32) {
    let m = mdec();
    m.pending = Some((buf, words.max(0) as usize * 2));
    if m.in_callback {
        return;
    }
    while let Some((buf, n)) = mdec().pending.take() {
        let m = mdec();
        for i in 0..n {
            *buf.add(i) = m.pixels.get(m.out_pos + i).copied().unwrap_or(0);
        }
        m.out_pos += n;
        if let Some(cb) = m.callback {
            m.in_callback = true;
            cb();
            mdec().in_callback = false;
        }
    }
}

/// `DecDCToutCallback(f)`: f se llama al acabar cada DecDCTout. Devuelve el anterior.
#[no_mangle]
pub extern "C" fn DecDCToutCallback(f: Option<extern "C" fn()>) -> Option<extern "C" fn()> {
    std::mem::replace(&mut mdec().callback, f)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Decodifica un fotograma de EA_LOGO.STR (si el disco está extraído) y lo deja en BMP para mirarlo.
    #[test]
    fn fotograma_de_ea_logo() {
        let p = std::env::var("MOH_TEST_STR")
            .unwrap_or(concat!(env!("MOH_REPO_DIR"), "/disc/extracted/MOVIE/INTRO/EA_LOGO.STR").into());
        let Ok(d) = std::fs::read(p) else { return };
        let want = std::env::var("MOH_TEST_FRAME").ok().and_then(|s| s.parse().ok()).unwrap_or(30u32);
        let mut frame = Vec::new();
        for s in d.chunks_exact(2336) {
            if s[2] & 4 != 0 || s[8..12] != [0x60, 0x01, 0x01, 0x80] {
                continue;
            }
            let fc = u32::from_le_bytes(s[16..20].try_into().unwrap());
            if fc == want {
                frame.extend_from_slice(&s[8 + 32..8 + 2048]);
            }
        }
        assert!(!frame.is_empty());
        frame.resize(frame.len() + 0x10000, 0);
        let mut rle = vec![0u32; 0x10000];
        unsafe { DecDCTvlc(frame.as_ptr(), rle.as_mut_ptr()) };
        let words = (rle[0] & 0xFFFF) as usize;
        let codes = unsafe { std::slice::from_raw_parts(rle.as_ptr().add(1) as *const u16, words * 2) };
        let mut px = Vec::new();
        decode_frame(codes, true, &mut px);
        assert_eq!(px.len(), 320 * 240, "macrobloques");
        // A BMP de 24 bits (los macrobloques van por columnas de 16 píxeles).
        let (w, h) = (320usize, 240usize);
        let mut bmp = Vec::new();
        let size = 54 + w * h * 3;
        bmp.extend_from_slice(b"BM");
        bmp.extend_from_slice(&(size as u32).to_le_bytes());
        bmp.extend_from_slice(&[0; 4]);
        bmp.extend_from_slice(&54u32.to_le_bytes());
        bmp.extend_from_slice(&40u32.to_le_bytes());
        bmp.extend_from_slice(&(w as i32).to_le_bytes());
        bmp.extend_from_slice(&(-(h as i32)).to_le_bytes());
        bmp.extend_from_slice(&1u16.to_le_bytes());
        bmp.extend_from_slice(&24u16.to_le_bytes());
        bmp.extend_from_slice(&[0; 24]);
        for y in 0..h {
            for x in 0..w {
                let mb = (x / 16) * (h / 16) + y / 16;
                let p = px[mb * 256 + (y % 16) * 16 + x % 16];
                let c = |s: u16| (((p >> s) & 31) << 3) as u8;
                bmp.extend_from_slice(&[c(10), c(5), c(0)]);
            }
        }
        if let Ok(out) = std::env::var("MOH_TEST_BMP") {
            std::fs::write(out, bmp).unwrap();
        }
    }
}
