//! La tarjeta de memoria (libmcrd: `MemCard*`), sobre una imagen de 128 KB en un archivo.
//!
//! La imagen tiene el formato de la tarjeta de verdad (el mismo `.mcr` que usan los emuladores): 16 bloques de 8 KB;
//! el bloque 0 lleva la cabecera («MC») y el directorio, un marco de 128 bytes por cada uno de los otros 15 bloques
//! (estado, tamaño, bloque siguiente y nombre). Un archivo ocupa uno o más bloques encadenados.
//!
//! La ranura 1 (puerto 0x00) es el archivo `MOH_CARD` o, si no se da, `tarjeta1.mcr` junto al ejecutable; si no existe,
//! la tarjeta está vacía y formateada, y el archivo se crea al guardar. La ranura 2 (0x10) no tiene tarjeta.
//!
//! En la consola las órdenes de leer, escribir y aceptar acababan más tarde, en la interrupción de la tarjeta, que
//! llamaba al callback; el juego las sigue con `MemCardSync`. Aquí acaban en el momento: el callback se llama antes de
//! volver y `MemCardSync` da el resultado a la primera.

use std::path::PathBuf;
use std::sync::Mutex;

const CARD_SIZE: usize = 128 * 1024;
const BLOCK: usize = 8192;
const FRAME: usize = 128;

const MC_NONE: i32 = 0;
const MC_NOT_EXIST: i32 = 1;
const MC_NEW_CARD: i32 = 3;
const MC_NOT_FORMAT: i32 = 4;
const MC_FILE_NOT_EXIST: i32 = 5;
const MC_ALREADY_EXIST: i32 = 6;
const MC_BLOCK_FULL: i32 = 7;

const FUNC_ACCEPT: i32 = 2;
const FUNC_READ_FILE: i32 = 3;
const FUNC_WRITE_FILE: i32 = 4;

/// Estados de un bloque en el directorio.
const ST_FREE: u32 = 0xA0;
const ST_FIRST: u32 = 0x51;
const ST_MIDDLE: u32 = 0x52;
const ST_LAST: u32 = 0x53;

struct Card {
    data: Vec<u8>,
    /// Dónde se guarda (None: solo en memoria, al repetir una grabación).
    path: Option<PathBuf>,
    /// La orden que acabó y su resultado, hasta que `MemCardSync` los recoge.
    done: Option<(i32, i32)>,
    /// La primera aceptación tras `MemCardStart` da tarjeta nueva, como al meterla.
    fresh: bool,
    callback: usize,
}

static CARD: Mutex<Option<Card>> = Mutex::new(None);

fn card_path() -> PathBuf {
    if let Ok(p) = std::env::var("MOH_CARD") {
        return PathBuf::from(p);
    }
    let dir = std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.to_path_buf()));
    dir.unwrap_or_default().join("tarjeta1.mcr")
}

fn checksum(f: &mut [u8]) {
    f[FRAME - 1] = f[..FRAME - 1].iter().fold(0, |a, b| a ^ b);
}

/// Una tarjeta recién formateada.
fn formatted() -> Vec<u8> {
    let mut d = vec![0u8; CARD_SIZE];
    let mut head = [0u8; FRAME];
    head[0] = b'M';
    head[1] = b'C';
    checksum(&mut head);
    d[..FRAME].copy_from_slice(&head);
    d[63 * FRAME..64 * FRAME].copy_from_slice(&head);
    for i in 1..16 {
        let f = &mut d[i * FRAME..(i + 1) * FRAME];
        f[0..4].copy_from_slice(&ST_FREE.to_le_bytes());
        f[8..10].copy_from_slice(&0xFFFFu16.to_le_bytes());
        checksum(f);
    }
    // La lista de sectores dañados, vacía.
    for i in 16..36 {
        let f = &mut d[i * FRAME..(i + 1) * FRAME];
        f[0..4].copy_from_slice(&0xFFFF_FFFFu32.to_le_bytes());
        f[8..10].copy_from_slice(&0xFFFFu16.to_le_bytes());
        checksum(f);
    }
    d
}

impl Card {
    fn formatted_ok(&self) -> bool {
        &self.data[0..2] == b"MC"
    }

    fn dir(&self, b: usize) -> &[u8] {
        &self.data[b * FRAME..(b + 1) * FRAME]
    }

    fn dir_mut(&mut self, b: usize) -> &mut [u8] {
        &mut self.data[b * FRAME..(b + 1) * FRAME]
    }

    fn state(&self, b: usize) -> u32 {
        u32::from_le_bytes(self.dir(b)[0..4].try_into().unwrap())
    }

    fn name(&self, b: usize) -> &[u8] {
        let n = &self.dir(b)[0x0A..0x0A + 21];
        &n[..n.iter().position(|&c| c == 0).unwrap_or(n.len())]
    }

    fn size(&self, b: usize) -> u32 {
        u32::from_le_bytes(self.dir(b)[4..8].try_into().unwrap())
    }

    fn next(&self, b: usize) -> Option<usize> {
        match u16::from_le_bytes(self.dir(b)[8..10].try_into().unwrap()) {
            n if (n as usize) < 15 => Some(n as usize + 1),
            _ => None,
        }
    }

    /// El primer bloque del archivo (1 a 15).
    fn find(&self, name: &[u8]) -> Option<usize> {
        (1..16).find(|&b| self.state(b) == ST_FIRST && self.name(b) == name)
    }

    /// Los bloques del archivo, en orden.
    fn chain(&self, first: usize) -> Vec<usize> {
        let mut v = vec![first];
        while let Some(n) = self.next(*v.last().unwrap()) {
            if v.len() >= 15 || v.contains(&n) {
                break;
            }
            v.push(n);
        }
        v
    }

    /// Copia entre el archivo y la memoria del juego (`offset` y `len` dentro del archivo).
    fn transfer(&mut self, name: &[u8], buf: *mut u8, offset: usize, len: usize, write: bool) -> i32 {
        let Some(first) = self.find(name) else { return MC_FILE_NOT_EXIST };
        let blocks = self.chain(first);
        if offset + len > blocks.len() * BLOCK {
            return MC_FILE_NOT_EXIST;
        }
        for i in 0..len {
            let p = offset + i;
            let at = blocks[p / BLOCK] * BLOCK + p % BLOCK;
            unsafe {
                if write {
                    self.data[at] = *buf.add(i);
                } else {
                    *buf.add(i) = self.data[at];
                }
            }
        }
        MC_NONE
    }

    fn create(&mut self, name: &[u8], blocks: usize) -> i32 {
        if self.find(name).is_some() {
            return MC_ALREADY_EXIST;
        }
        let free: Vec<usize> = (1..16).filter(|&b| self.state(b) & 0xF0 == ST_FREE).take(blocks).collect();
        if blocks == 0 || free.len() < blocks {
            return MC_BLOCK_FULL;
        }
        for (i, &b) in free.iter().enumerate() {
            let state = match i {
                0 => ST_FIRST,
                _ if i + 1 == blocks => ST_LAST,
                _ => ST_MIDDLE,
            };
            let next = free.get(i + 1).map_or(0xFFFF, |&n| (n - 1) as u16);
            let f = self.dir_mut(b);
            f.fill(0);
            f[0..4].copy_from_slice(&state.to_le_bytes());
            if i == 0 {
                f[4..8].copy_from_slice(&((blocks * BLOCK) as u32).to_le_bytes());
                let n = name.len().min(20);
                f[0x0A..0x0A + n].copy_from_slice(&name[..n]);
            }
            f[8..10].copy_from_slice(&next.to_le_bytes());
            checksum(f);
            self.data[b * BLOCK..(b + 1) * BLOCK].fill(0);
        }
        MC_NONE
    }

    fn delete(&mut self, name: &[u8]) -> i32 {
        let Some(first) = self.find(name) else { return MC_FILE_NOT_EXIST };
        for b in self.chain(first) {
            // Borrado: el estado pasa a 0xA1/0xA2/0xA3 (libre, pero se puede recuperar), como hace la BIOS.
            let f = self.dir_mut(b);
            f[0] = (f[0] & 0x0F) | 0xA0;
            checksum(f);
        }
        MC_NONE
    }

    fn save(&self) {
        let Some(path) = &self.path else { return };
        if let Err(e) = std::fs::write(path, &self.data) {
            crate::log!("tarjeta: no se puede escribir {}: {e}", path.display());
        }
    }
}

/// Lo que hay ahora en la tarjeta de la ranura 1 (su archivo, o una recién formateada si no hay).
pub fn image() -> Vec<u8> {
    let path = card_path();
    match std::fs::read(&path) {
        Ok(d) if d.len() == CARD_SIZE => {
            crate::log!("tarjeta: {}", path.display());
            d
        }
        Ok(_) => {
            crate::log!("tarjeta: {} no mide 128 KB; uso una vacía", path.display());
            formatted()
        }
        Err(_) => formatted(),
    }
}

fn with<R>(f: impl FnOnce(&mut Card) -> R) -> R {
    let mut g = CARD.lock().unwrap();
    let c = g.get_or_insert_with(|| match crate::replay::card() {
        Some(data) => {
            let whose = if crate::net::card().is_some() { "la del anfitrión, en red" } else { "la de la grabación" };
            crate::log!("tarjeta: {whose} (no se guarda)");
            Card { data, path: None, done: None, fresh: true, callback: 0 }
        }
        None => Card { data: image(), path: Some(card_path()), done: None, fresh: true, callback: 0 },
    });
    f(c)
}

unsafe fn cstr<'a>(p: *const u8) -> &'a [u8] {
    if p.is_null() {
        return &[];
    }
    std::ffi::CStr::from_ptr(p as *const i8).to_bytes()
}

/// `*` vale cualquier resto y `?` cualquier letra, como en el directorio de la BIOS.
fn matches(pat: &[u8], name: &[u8]) -> bool {
    match (pat.first(), name.first()) {
        (None, None) => true,
        (Some(b'*'), _) => true,
        (Some(b'?'), Some(_)) => matches(&pat[1..], &name[1..]),
        (Some(a), Some(b)) if a == b => matches(&pat[1..], &name[1..]),
        _ => false,
    }
}

/// Acaba una orden: se queda para `MemCardSync` y avisa al callback, como la interrupción de la tarjeta.
fn finish(func: i32, result: i32) {
    let cb = with(|c| {
        c.done = Some((func, result));
        c.callback
    });
    if cb != 0 {
        let f: extern "C" fn() = unsafe { std::mem::transmute(cb) };
        f();
    }
}

#[no_mangle]
pub extern "C" fn MemCardInit(_val: i32) {
    with(|c| c.done = None);
}

#[no_mangle]
pub extern "C" fn MemCardEnd() {}

#[no_mangle]
pub extern "C" fn MemCardStart() {
    with(|c| c.fresh = true);
}

#[no_mangle]
pub extern "C" fn MemCardStop() {}

#[no_mangle]
pub extern "C" fn MemCardCallback(cb: usize) -> usize {
    with(|c| std::mem::replace(&mut c.callback, cb))
}

/// `MemCardAccept(puerto)`: comprueba la tarjeta (presente, nueva, formateada).
#[no_mangle]
pub extern "C" fn MemCardAccept(chan: i32) -> i32 {
    let r = if chan != 0 {
        MC_NOT_EXIST
    } else {
        with(|c| match (c.formatted_ok(), std::mem::take(&mut c.fresh)) {
            (false, _) => MC_NOT_FORMAT,
            (true, true) => MC_NEW_CARD,
            (true, false) => MC_NONE,
        })
    };
    finish(FUNC_ACCEPT, r);
    1
}

/// `MemCardSync(modo, &orden, &resultado)`: 1 si la orden acabó (y cuál, con su resultado), -1 si no hay ninguna.
#[no_mangle]
pub unsafe extern "C" fn MemCardSync(_mode: i32, cmd: *mut i32, result: *mut i32) -> i32 {
    match with(|c| c.done.take()) {
        Some((f, r)) => {
            if !cmd.is_null() {
                *cmd = f;
            }
            if !result.is_null() {
                *result = r;
            }
            1
        }
        None => -1,
    }
}

#[no_mangle]
pub unsafe extern "C" fn MemCardReadFile(chan: i32, name: *const u8, buf: *mut u8, offset: i32, len: i32) -> i32 {
    let r = match chan {
        0 => with(|c| c.transfer(cstr(name), buf, offset as usize, len as usize, false)),
        _ => MC_NOT_EXIST,
    };
    finish(FUNC_READ_FILE, r);
    1
}

#[no_mangle]
pub unsafe extern "C" fn MemCardWriteFile(chan: i32, name: *const u8, buf: *mut u8, offset: i32, len: i32) -> i32 {
    let r = match chan {
        0 => with(|c| {
            let r = c.transfer(cstr(name), buf, offset as usize, len as usize, true);
            if r == MC_NONE {
                c.save();
            }
            r
        }),
        _ => MC_NOT_EXIST,
    };
    finish(FUNC_WRITE_FILE, r);
    1
}

#[no_mangle]
pub unsafe extern "C" fn MemCardCreateFile(chan: i32, name: *const u8, blocks: i32) -> i32 {
    if chan != 0 {
        return MC_NOT_EXIST;
    }
    with(|c| {
        let r = c.create(cstr(name), blocks.max(0) as usize);
        if r == MC_NONE {
            c.save();
        }
        r
    })
}

#[no_mangle]
pub unsafe extern "C" fn MemCardDeleteFile(chan: i32, name: *const u8) -> i32 {
    if chan != 0 {
        return MC_NOT_EXIST;
    }
    with(|c| {
        let r = c.delete(cstr(name));
        if r == MC_NONE {
            c.save();
        }
        r
    })
}

#[no_mangle]
pub extern "C" fn MemCardFormat(chan: i32) -> i32 {
    if chan != 0 {
        return MC_NOT_EXIST;
    }
    with(|c| {
        c.data = formatted();
        c.save();
    });
    MC_NONE
}

/// `MemCardClose()`: cerraría el archivo de una lectura o escritura a medias. Aquí no queda ninguno abierto.
#[no_mangle]
pub extern "C" fn MemCardClose() {}

/// La entrada de directorio de libmcrd (`DIRENTRY`, 40 bytes).
/// El nombre puede llenar los 20 bytes sin terminador, y el juego lo copia con `sprintf("%s")`: `attr`, detrás, tiene
/// que valer 0 para que corte ahí.
#[repr(C)]
pub struct DirEnt {
    name: [u8; 20],
    attr: i32,
    size: i32,
    next: usize,
    head: i32,
    system: [u8; 4],
}

/// `MemCardGetDirentry(puerto, patrón, entradas, &cuántas, saltar, máximo)`.
#[no_mangle]
pub unsafe extern "C" fn MemCardGetDirentry(
    chan: i32,
    pat: *const u8,
    out: *mut DirEnt,
    count: *mut i32,
    skip: i32,
    max: i32,
) -> i32 {
    if chan != 0 {
        return MC_NOT_EXIST;
    }
    let pat = cstr(pat).to_vec();
    let found: Vec<DirEnt> = with(|c| {
        (1..16)
            .filter(|&b| c.state(b) == ST_FIRST && matches(&pat, c.name(b)))
            .map(|b| {
                let mut name = [0u8; 20];
                let n = c.name(b);
                name[..n.len().min(20)].copy_from_slice(&n[..n.len().min(20)]);
                DirEnt { name, attr: 0, size: c.size(b) as i32, next: 0, head: b as i32, system: [0; 4] }
            })
            .collect()
    });
    let mut n = 0;
    for e in found.into_iter().skip(skip.max(0) as usize).take(max.max(0) as usize) {
        if !out.is_null() {
            out.add(n).write(e);
        }
        n += 1;
    }
    if !count.is_null() {
        *count = n as i32;
    }
    MC_NONE
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crear_escribir_leer_borrar() {
        let mut c = Card { data: formatted(), path: None, done: None, fresh: false, callback: 0 };
        assert_eq!(c.create(b"BASLUS-00974MOH", 2), MC_NONE);
        assert_eq!(c.create(b"BASLUS-00974MOH", 1), MC_ALREADY_EXIST);
        let mut src: Vec<u8> = (0..BLOCK * 2).map(|i| i as u8).collect();
        assert_eq!(c.transfer(b"BASLUS-00974MOH", src.as_mut_ptr(), 0, src.len(), true), MC_NONE);
        let mut dst = vec![0u8; BLOCK * 2];
        assert_eq!(c.transfer(b"BASLUS-00974MOH", dst.as_mut_ptr(), 0, dst.len(), false), MC_NONE);
        assert_eq!(src, dst);
        assert_eq!(c.create(b"OTRO", 14), MC_BLOCK_FULL);
        assert_eq!(c.delete(b"BASLUS-00974MOH"), MC_NONE);
        assert_eq!(c.find(b"BASLUS-00974MOH"), None);
        assert_eq!(c.create(b"OTRO", 15), MC_NONE);
        assert!(matches(b"*", b"X") && matches(b"BA?L*", b"BASLUS") && !matches(b"BA", b"BAS"));
    }
}
