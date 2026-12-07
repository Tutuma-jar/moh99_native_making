//! Gráficos del disco para las pantallas propias del puerto (la sala de espera, lobby.rs): archivos del CD por su ruta
//! (ISO 9660), los contenedores `.RSC` de la shell y las imágenes TIM que llevan dentro, pasadas a RGBA.
//!
//! Se lee de la imagen del disco directamente (psx/cd.rs), sin pasar por el CD del juego ni tocar su memoria.

use crate::psx::cd::{read_raw, RAW};

/// Bytes de datos de un sector (modo 2, forma 1).
const DATA: usize = 2048;

fn sector(lba: u32) -> Option<Vec<u8>> {
    let mut raw = [0u8; RAW as usize];
    read_raw(lba, &mut raw).then(|| raw[24..24 + DATA].to_vec())
}

fn read_extent(lba: u32, size: usize) -> Option<Vec<u8>> {
    let mut out = Vec::with_capacity(size.next_multiple_of(DATA));
    for i in 0..size.div_ceil(DATA) as u32 {
        out.extend(sector(lba + i)?);
    }
    out.truncate(size);
    Some(out)
}

/// Un archivo del disco por su ruta («DATA\SCR2\MUNIF.RSC»; sin «;1»).
pub fn file(path: &str) -> Option<Vec<u8>> {
    let pvd = sector(16)?;
    let root = &pvd[156..156 + 34];
    let (mut lba, mut size) =
        (u32::from_le_bytes(root[2..6].try_into().ok()?), u32::from_le_bytes(root[10..14].try_into().ok()?));
    let parts: Vec<&str> = path.split(['\\', '/']).filter(|p| !p.is_empty()).collect();
    for (i, part) in parts.iter().enumerate() {
        let dir = read_extent(lba, size as usize)?;
        let last = i + 1 == parts.len();
        let mut found = None;
        // Las entradas de un directorio no cruzan sectores: un 0 de longitud salta al siguiente.
        let mut o = 0;
        while o < dir.len() {
            let len = dir[o] as usize;
            if len == 0 {
                o = (o / DATA + 1) * DATA;
                continue;
            }
            let e = &dir[o..(o + len).min(dir.len())];
            let name_len = e[32] as usize;
            let name = String::from_utf8_lossy(&e[33..33 + name_len]);
            let name = name.split(';').next().unwrap_or("");
            if name.eq_ignore_ascii_case(part) && ((e[25] & 2 != 0) != last) {
                found = Some((
                    u32::from_le_bytes(e[2..6].try_into().ok()?),
                    u32::from_le_bytes(e[10..14].try_into().ok()?),
                ));
                break;
            }
            o += len;
        }
        (lba, size) = found?;
    }
    read_extent(lba, size as usize)
}

/// Las entradas de un `.RSC`: cabecera de 0x40, número de entradas en 0x40 y, desde 0x48, entradas de 0x50 bytes
/// (nombre de 0x44, tamaño y desplazamiento).
pub fn rsc(data: &[u8]) -> Vec<(String, &[u8])> {
    let rd = |o: usize| data.get(o..o + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()) as usize);
    let n = rd(0x40).unwrap_or(0).min(4096);
    let mut out = Vec::new();
    for i in 0..n {
        let e = 0x48 + i * 0x50;
        let Some(raw) = data.get(e..e + 0x44) else {
            break;
        };
        let name = String::from_utf8_lossy(&raw[..raw.iter().position(|&c| c == 0).unwrap_or(raw.len())]).into_owned();
        let (Some(size), Some(off)) = (rd(e + 0x44), rd(e + 0x48)) else {
            break;
        };
        if let Some(b) = data.get(off..off + size) {
            out.push((name, b));
        }
    }
    out
}

/// Una imagen en color de 24 bits con transparencia: 0xAARRGGBB (A, 0 o 255).
#[derive(Clone, Default)]
pub struct Image {
    pub w: usize,
    pub h: usize,
    pub px: Vec<u32>,
}

fn rgb15(v: u16) -> u32 {
    if v == 0 {
        return 0; // el negro puro de la PlayStation es transparente
    }
    let c = |s: u16| {
        let x = ((v >> s) & 31) as u32;
        (x << 3) | (x >> 2)
    };
    0xFF00_0000 | c(0) << 16 | c(5) << 8 | c(10)
}

/// Una imagen TIM de 4, 8 o 16 bits (None si no lo es o está recortada, como las comprimidas).
pub fn tim(b: &[u8]) -> Option<Image> {
    let u32_at = |o: usize| b.get(o..o + 4).map(|x| u32::from_le_bytes(x.try_into().unwrap()));
    let u16_at = |o: usize| b.get(o..o + 2).map(|x| u16::from_le_bytes(x.try_into().unwrap()));
    if u32_at(0)? != 0x10 {
        return None;
    }
    let flags = u32_at(4)?;
    let bpp = flags & 3;
    let mut p = 8;
    let mut clut = Vec::new();
    if flags & 8 != 0 {
        let len = u32_at(p)? as usize;
        let (cw, ch) = (u16_at(p + 8)? as usize, u16_at(p + 10)? as usize);
        clut = (0..cw * ch).map(|i| u16_at(p + 12 + 2 * i)).collect::<Option<_>>()?;
        p += len;
    }
    let (iw, ih) = (u16_at(p + 8)? as usize, u16_at(p + 10)? as usize);
    let data = b.get(p + 12..)?;
    let w = match bpp {
        0 => iw * 4,
        1 => iw * 2,
        _ => iw,
    };
    let mut px = Vec::with_capacity(w * ih);
    for i in 0..w * ih {
        let v = match bpp {
            0 => *clut.get(((*data.get(i / 2)? >> (4 * (i & 1))) & 15) as usize)?,
            1 => *clut.get(*data.get(i)? as usize)?,
            _ => u16::from_le_bytes([*data.get(2 * i)?, *data.get(2 * i + 1)?]),
        };
        px.push(rgb15(v));
    }
    Some(Image { w, h: ih, px })
}

/// Las imágenes de un `.RSC` del disco, por el nombre de su archivo sin carpeta ni extensión («left», «weap01»…).
pub fn rsc_images(path: &str) -> Vec<(String, Image)> {
    let Some(data) = file(path) else {
        crate::log!("recursos: no encuentro {path} en el disco");
        return Vec::new();
    };
    rsc(&data)
        .into_iter()
        .filter_map(|(name, b)| {
            let short = name.rsplit(['\\', '/']).next().unwrap_or(&name);
            let short = short.split('.').next().unwrap_or(short).to_ascii_lowercase();
            Some((short, tim(b)?))
        })
        .collect()
}
