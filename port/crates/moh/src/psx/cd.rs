//! libds (el CD): sectores leídos de la imagen del disco (`disc/*.bin`, MODE2/2352, una pista).
//!
//! El juego hace su propia búsqueda de archivos sobre el ISO 9660 (src/main/main_text2.c, CdSearchFile) y solo pide
//! sectores con `DsRead`, así que basta con servir sectores. En la consola, `DsRead` lanzaba la lectura y volvía; al
//! acabar, una interrupción llamaba al callback de lectura (estado 2, `DslComplete`). El juego espera a ese callback
//! dando vueltas sobre una variable (`while (g_CdReadBusy[0] != 0) {}`), así que aquí la lectura se hace dentro de
//! `DsRead` y el callback se llama antes de volver. Si el callback pide otra lectura (el flujo de compartimentos de
//! src/level/cd.c), se encola y la hace el `DsRead` de fuera, para no anidar.
//!
//! La imagen se busca en `MOH_DISC` (ruta del `.bin`), si no junto al ejecutable y, si no, en `disc/` del repositorio.

use crate::log;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::PathBuf;
use std::sync::Mutex;

pub const RAW: u64 = 2352;
/// Modo del CD (`CdlModeSize1`): sectores de 2340 bytes (todo menos los 12 de sincronía) en vez de 2048.
const MODE_SIZE1: u8 = 0x20;

/// Estados que llegan a los callbacks de libds.
const DSL_COMPLETE: u8 = 2;
const DSL_DISK_ERROR: u8 = 5;

type ReadCb = Option<unsafe extern "C" fn(u8, *mut u8)>;
type GenericCb = Option<unsafe extern "C" fn()>;

struct Disc {
    file: File,
    sectors: u32,
}

static DISC: Mutex<Option<Disc>> = Mutex::new(None);
static mut READ_CB: ReadCb = None;
static mut DATA_CB: GenericCb = None;
static mut SYNC_CB: GenericCb = None;
static mut READY_CB: GenericCb = None;
static mut CMD_ID: i32 = 0;
/// Último resultado del controlador. `RESULT[0]` es el estado: 0x02 (motor en marcha).
static mut RESULT: [u8; 8] = [0x02, 0, 0, 0, 0, 0, 0, 0];

struct Pending {
    lba: u32,
    sectors: u32,
    buf: *mut u8,
    mode: u8,
}
static mut QUEUE: Vec<Pending> = Vec::new();
static mut IN_READ: bool = false;

/// Para los savestates (savestate.rs): los callbacks y el último resultado (entre dos pasos no hay lecturas a medias:
/// `DsRead` las acaba dentro).
#[derive(Clone, Copy)]
pub struct Snap(ReadCb, GenericCb, GenericCb, GenericCb, i32, [u8; 8]);

pub fn save() -> Snap {
    unsafe {
        if !(*std::ptr::addr_of!(QUEUE)).is_empty() || IN_READ {
            log!("savestate: el CD tiene lecturas a medias");
        }
        Snap(READ_CB, DATA_CB, SYNC_CB, READY_CB, CMD_ID, RESULT)
    }
}

pub fn load(s: &Snap) {
    unsafe {
        (READ_CB, DATA_CB, SYNC_CB, READY_CB, CMD_ID, RESULT) = (s.0, s.1, s.2, s.3, s.4, s.5);
    }
}

fn find_image() -> Option<PathBuf> {
    if let Ok(p) = std::env::var("MOH_DISC") {
        return Some(PathBuf::from(p));
    }
    // Primero junto al ejecutable (la carpeta portátil lleva el suyo), luego en disc/ del repositorio.
    let mut dirs = Vec::new();
    if let Some(d) = std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.to_path_buf())) {
        dirs.push(d);
    }
    dirs.push(PathBuf::from(env!("MOH_REPO_DIR")).join("disc"));
    for d in dirs {
        let Ok(rd) = std::fs::read_dir(&d) else { continue };
        let mut bins: Vec<PathBuf> = rd
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("bin")))
            .collect();
        bins.sort();
        if let Some(b) = bins.into_iter().next() {
            return Some(b);
        }
    }
    None
}

/// Huella de la imagen del disco (su tamaño y sus primeros 64 sectores: el volumen y los directorios), para ver en red
/// (net.rs) que los dos PCs juegan con el mismo disco. 0 si no hay imagen.
pub fn fingerprint() -> u64 {
    let Some(mut f) = find_image().and_then(|p| File::open(p).ok()) else { return 0 };
    let len = f.metadata().map(|m| m.len()).unwrap_or(0);
    let mut head = vec![0u8; (64 * RAW).min(len) as usize];
    if f.read_exact(&mut head).is_err() {
        return 0;
    }
    crate::replay::hash(&head) ^ len.rotate_left(32)
}

fn open() -> bool {
    let mut g = DISC.lock().unwrap();
    if g.is_some() {
        return true;
    }
    let Some(path) = find_image() else {
        log!("cd: no encuentro la imagen del disco (pon la ruta del .bin en MOH_DISC)");
        return false;
    };
    let mut file = match File::open(&path) {
        Ok(f) => f,
        Err(e) => {
            log!("cd: no puedo abrir {}: {e}", path.display());
            return false;
        }
    };
    let len = file.metadata().map(|m| m.len()).unwrap_or(0);
    // El descriptor de volumen primario, en el sector 16: "\x01CD001".
    let mut pvd = [0u8; 6];
    let ok = file.seek(SeekFrom::Start(16 * RAW + 24)).is_ok() && file.read_exact(&mut pvd).is_ok();
    if !ok || &pvd != b"\x01CD001" || len % RAW != 0 {
        log!("cd: {} no parece una imagen MODE2/2352", path.display());
        return false;
    }
    log!("cd: imagen {} ({} sectores)", path.display(), len / RAW);
    *g = Some(Disc { file, sectors: (len / RAW) as u32 });
    true
}

/// Lee `n` sectores desde `lba` a `buf`, con el tamaño que pide el modo.
unsafe fn read_sectors(lba: u32, n: u32, buf: *mut u8, mode: u8) -> bool {
    let mut g = DISC.lock().unwrap();
    let Some(d) = g.as_mut() else { return false };
    if lba + n > d.sectors {
        log!("cd: lectura fuera del disco ({lba}+{n})");
        return false;
    }
    let (skip, size) = if mode & MODE_SIZE1 != 0 { (12, 2340) } else { (24, 2048) };
    let mut raw = vec![0u8; (n as u64 * RAW) as usize];
    if d.file.seek(SeekFrom::Start(lba as u64 * RAW)).is_err() || d.file.read_exact(&mut raw).is_err() {
        log!("cd: error leyendo la imagen ({lba}+{n})");
        return false;
    }
    for (i, s) in raw.chunks_exact(RAW as usize).enumerate() {
        std::ptr::copy_nonoverlapping(s.as_ptr().add(skip), buf.add(i * size), size);
    }
    RESULT[0] = 0x02;
    true
}

/// Un sector entero (2352 bytes) de la imagen, para la lectura continua de los vídeos (stream.rs).
pub fn read_raw(lba: u32, out: &mut [u8; RAW as usize]) -> bool {
    if !open() {
        return false;
    }
    let mut g = DISC.lock().unwrap();
    let Some(d) = g.as_mut() else { return false };
    lba < d.sectors && d.file.seek(SeekFrom::Start(lba as u64 * RAW)).is_ok() && d.file.read_exact(out).is_ok()
}

fn bcd(v: u8) -> u8 {
    (v >> 4) * 10 + (v & 15)
}
fn to_bcd(v: u32) -> u8 {
    ((v / 10) << 4 | (v % 10)) as u8
}

/// `CdlLOC` (minuto, segundo, sector en BCD) a sector lógico: el 00:02:00 es el 0.
#[no_mangle]
pub unsafe extern "C" fn DsPosToInt(p: *const u8) -> i32 {
    let (m, s, f) = (bcd(*p) as i32, bcd(*p.add(1)) as i32, bcd(*p.add(2)) as i32);
    (m * 60 + s) * 75 + f - 150
}

#[no_mangle]
pub unsafe extern "C" fn DsIntToPos(i: i32, p: *mut u8) -> *mut u8 {
    let i = (i + 150) as u32;
    *p = to_bcd(i / 75 / 60);
    *p.add(1) = to_bcd(i / 75 % 60);
    *p.add(2) = to_bcd(i % 75);
    p
}

#[no_mangle]
pub extern "C" fn DsInit() -> i32 {
    open() as i32
}

#[no_mangle]
pub extern "C" fn DsReset() -> i32 {
    1
}

#[no_mangle]
pub extern "C" fn DsClose() {}

#[no_mangle]
pub unsafe extern "C" fn DsFlush() {
    if !IN_READ {
        (*std::ptr::addr_of_mut!(QUEUE)).clear();
    }
}

/// Escribe el resultado de una orden: solo el byte de estado. Los juegos dan búferes del tamaño de lo que devuelve
/// cada orden (Movie_ResetAudio, uno de 4 bytes en la pila), así que escribir más los pisa.
unsafe fn put_status(result: *mut u8) {
    if !result.is_null() {
        *result = RESULT[0];
    }
}

/// `DsControl(com, param, result)` y `DsControlB`: órdenes al controlador (modo, posición, pausa…). Las lecturas ya
/// llevan su posición y su modo; solo importan la pausa y la parada (CdlPause, CdlStop), que cortan la lectura
/// continua de un vídeo.
#[no_mangle]
pub unsafe extern "C" fn DsControl(com: u8, _param: *const u8, result: *mut u8) -> i32 {
    if com == 8 || com == 9 {
        crate::psx::stream::stop();
    }
    put_status(result);
    CMD_ID += 1;
    CMD_ID
}

#[no_mangle]
pub unsafe extern "C" fn DsControlB(com: u8, param: *const u8, result: *mut u8) -> i32 {
    DsControl(com, param, result);
    1
}

/// `DsRead(pos, sectores, búfer, modo)`: devuelve el número de orden (> 0), o 0 si no se pudo.
#[no_mangle]
pub unsafe extern "C" fn DsRead(pos: *const u8, sectors: i32, buf: *mut u8, mode: i32) -> i32 {
    if !open() || sectors <= 0 {
        return 0;
    }
    let lba = DsPosToInt(pos);
    if lba < 0 {
        return 0;
    }
    let q = &mut *std::ptr::addr_of_mut!(QUEUE);
    q.push(Pending { lba: lba as u32, sectors: sectors as u32, buf, mode: mode as u8 });
    CMD_ID += 1;
    let id = CMD_ID;
    if IN_READ {
        return id; // la hace el DsRead de fuera, al volver del callback
    }
    IN_READ = true;
    while !q.is_empty() {
        let r = q.remove(0);
        let ok = read_sectors(r.lba, r.sectors, r.buf, r.mode);
        if let Some(cb) = READ_CB {
            cb(if ok { DSL_COMPLETE } else { DSL_DISK_ERROR }, std::ptr::addr_of_mut!(RESULT) as *mut u8);
        }
    }
    IN_READ = false;
    id
}

/// `DsReadSync(result)`: 0 si la lectura acabó, > 0 si sigue (aquí siempre acabó).
#[no_mangle]
pub unsafe extern "C" fn DsReadSync(result: *mut u8) -> i32 {
    put_status(result);
    0
}

#[no_mangle]
pub unsafe extern "C" fn DsReadCallback(f: ReadCb) -> ReadCb {
    std::mem::replace(&mut *std::ptr::addr_of_mut!(READ_CB), f)
}

#[no_mangle]
pub unsafe extern "C" fn DsDataCallback(f: GenericCb) -> GenericCb {
    std::mem::replace(&mut *std::ptr::addr_of_mut!(DATA_CB), f)
}

#[no_mangle]
pub unsafe extern "C" fn DsSyncCallback(f: GenericCb) -> GenericCb {
    std::mem::replace(&mut *std::ptr::addr_of_mut!(SYNC_CB), f)
}

#[no_mangle]
pub unsafe extern "C" fn DsReadyCallback(f: GenericCb) -> GenericCb {
    std::mem::replace(&mut *std::ptr::addr_of_mut!(READY_CB), f)
}

/// `CdReadCallback` de libcd. `main` la llama con 1 tras DsInit (quizá un resto); se guarda como el de libds.
#[no_mangle]
pub unsafe extern "C" fn CdReadCallback(f: usize) -> usize {
    let _ = f;
    0
}

/// `DsMix(vol)`: cuánto de cada canal del audio del CD va a cada lado (izquierdo al izquierdo, izquierdo al derecho,
/// derecho al derecho, derecho al izquierdo; 0x80 es tal cual).
#[no_mangle]
pub unsafe extern "C" fn DsMix(vol: *const u8) -> i32 {
    crate::psx::spu::set_cd_mix([*vol, *vol.add(1), *vol.add(2), *vol.add(3)]);
    1
}
