//! Mandos de Sony (DualShock 4 y DualSense), por cable o Bluetooth. Windows no los da por XInput: se leen sus
//! informes HID tal cual.
//!
//! Un hilo busca cada 2 s los mandos de Sony conectados y abre un hilo lector por cada uno nuevo, que se queda
//! esperando sus informes y deja los botones del último en un atómico. El juego (video.rs) solo mira los atómicos, así
//! que leer el mando no lo frena nunca.
//!
//! Botones: ✕ ○ □ △ los suyos, L1/R1/L2/R2, Options es Start y Share/Create es Select; el stick izquierdo hace de
//! cruceta.

use crate::psx::pad::btn;
use std::ffi::c_void;
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::Mutex;

const SONY: u16 = 0x054C;
/// DualShock 4 (las dos versiones y el adaptador inalámbrico), DualSense y DualSense Edge.
const DS4: [u16; 3] = [0x05C4, 0x09CC, 0x0BA0];
const DS5: [u16; 2] = [0x0CE6, 0x0DF2];

/// Mandos abiertos: su ruta y sus botones (bit 31: conectado).
static PADS: Mutex<Vec<(Vec<u16>, &'static AtomicU32)>> = Mutex::new(Vec::new());
const CONNECTED: u32 = 1 << 31;

#[repr(C)]
#[derive(Default, Clone, Copy)]
struct Guid {
    a: u32,
    b: u16,
    c: u16,
    d: [u8; 8],
}

#[repr(C)]
struct IfaceData {
    size: u32,
    class: Guid,
    flags: u32,
    reserved: usize,
}

#[repr(C)]
#[derive(Default)]
struct Attributes {
    size: u32,
    vendor: u16,
    product: u16,
    version: u16,
}

#[link(name = "hid")]
extern "system" {
    fn HidD_GetHidGuid(guid: *mut Guid);
    fn HidD_GetAttributes(h: isize, attr: *mut Attributes) -> u8;
}

#[link(name = "setupapi")]
extern "system" {
    fn SetupDiGetClassDevsW(guid: *const Guid, enumerator: *const u16, parent: isize, flags: u32) -> isize;
    fn SetupDiEnumDeviceInterfaces(set: isize, info: *mut c_void, guid: *const Guid, i: u32, d: *mut IfaceData) -> i32;
    fn SetupDiGetDeviceInterfaceDetailW(
        set: isize,
        d: *mut IfaceData,
        detail: *mut u8,
        size: u32,
        required: *mut u32,
        info: *mut c_void,
    ) -> i32;
    fn SetupDiDestroyDeviceInfoList(set: isize) -> i32;
}

#[link(name = "kernel32")]
extern "system" {
    fn CreateFileW(name: *const u16, access: u32, share: u32, sec: *mut c_void, disp: u32, flags: u32, tmpl: isize)
        -> isize;
    fn ReadFile(h: isize, buf: *mut u8, len: u32, read: *mut u32, ov: *mut c_void) -> i32;
    fn CloseHandle(h: isize) -> i32;
}

const DIGCF_PRESENT: u32 = 0x2;
const DIGCF_DEVICEINTERFACE: u32 = 0x10;
const GENERIC_READ: u32 = 0x8000_0000;
const GENERIC_WRITE: u32 = 0x4000_0000;
const FILE_SHARE_RW: u32 = 0x3;
const OPEN_EXISTING: u32 = 3;
const INVALID: isize = -1;

/// Rutas de los dispositivos HID presentes.
fn hid_paths() -> Vec<Vec<u16>> {
    let mut out = Vec::new();
    unsafe {
        let mut guid = Guid::default();
        HidD_GetHidGuid(&mut guid);
        let set = SetupDiGetClassDevsW(&guid, std::ptr::null(), 0, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if set == INVALID {
            return out;
        }
        for i in 0.. {
            let mut d = IfaceData { size: size_of::<IfaceData>() as u32, class: Guid::default(), flags: 0, reserved: 0 };
            if SetupDiEnumDeviceInterfaces(set, std::ptr::null_mut(), &guid, i, &mut d) == 0 {
                break;
            }
            let mut need = 0u32;
            SetupDiGetDeviceInterfaceDetailW(set, &mut d, std::ptr::null_mut(), 0, &mut need, std::ptr::null_mut());
            if need < 8 {
                continue;
            }
            // SP_DEVICE_INTERFACE_DETAIL_DATA_W: cbSize (6 en 32 bits, 8 en 64) y la ruta.
            let mut buf = vec![0u8; need as usize + 2];
            (buf.as_mut_ptr() as *mut u32).write_unaligned(if cfg!(target_pointer_width = "64") { 8 } else { 6 });
            if SetupDiGetDeviceInterfaceDetailW(set, &mut d, buf.as_mut_ptr(), need, &mut need, std::ptr::null_mut())
                == 0
            {
                continue;
            }
            let path: Vec<u16> = buf[4..].chunks_exact(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect();
            let len = path.iter().position(|&c| c == 0).unwrap_or(path.len());
            let mut path = path[..len].to_vec();
            path.push(0);
            out.push(path);
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    out
}

/// Botones de un informe (`r[0]` es su número) en el formato del puerto, o None si no es uno que se entienda.
fn decode(r: &[u8], ds5: bool) -> Option<u16> {
    // Desplazamiento de los sticks y de los botones según el informe:
    // - 0x01 de DS4 (cable o Bluetooth sencillo) y de DualSense por Bluetooth sencillo: sticks en 1, botones en 5.
    // - 0x01 de DualSense por cable: sticks en 1, botones en 8.
    // - 0x11 de DS4 por Bluetooth: todo dos más (sticks en 3, botones en 7).
    // - 0x31 de DualSense por Bluetooth: todo uno más que por cable (sticks en 2, botones en 9).
    let (sticks, buttons) = match (r.first()?, ds5) {
        (0x01, false) => (1, 5),
        (0x01, true) if r.len() >= 64 => (1, 8),
        (0x01, true) => (1, 5),
        (0x11, false) => (3, 7),
        (0x31, true) => (2, 9),
        _ => return None,
    };
    if r.len() < buttons + 2 {
        return None;
    }
    let (lx, ly) = (r[sticks] as i32 - 128, r[sticks + 1] as i32 - 128);
    let (b0, b1) = (r[buttons], r[buttons + 1]);
    let mut b = 0;
    // La cruceta es un «sombrero»: 0 arriba y en el sentido de las agujas del reloj; 8, suelta.
    let hat = b0 & 0xF;
    if matches!(hat, 7 | 0 | 1) {
        b |= btn::UP;
    }
    if matches!(hat, 1..=3) {
        b |= btn::RIGHT;
    }
    if matches!(hat, 3..=5) {
        b |= btn::DOWN;
    }
    if matches!(hat, 5..=7) {
        b |= btn::LEFT;
    }
    for (bit, p) in [(0x10, btn::SQUARE), (0x20, btn::CROSS), (0x40, btn::CIRCLE), (0x80, btn::TRIANGLE)] {
        if b0 & bit != 0 {
            b |= p;
        }
    }
    for (bit, p) in [
        (0x01, btn::L1),
        (0x02, btn::R1),
        (0x04, btn::L2),
        (0x08, btn::R2),
        (0x10, btn::SELECT),
        (0x20, btn::START),
    ] {
        if b1 & bit != 0 {
            b |= p;
        }
    }
    // El stick izquierdo, como la cruceta (con la misma zona muerta que XInput: un 24 %).
    const DEAD: i32 = 31;
    if lx < -DEAD {
        b |= btn::LEFT;
    }
    if lx > DEAD {
        b |= btn::RIGHT;
    }
    if ly < -DEAD {
        b |= btn::UP;
    }
    if ly > DEAD {
        b |= btn::DOWN;
    }
    Some(b)
}

/// Hilo lector de un mando: hasta que deja de responder (desconectado).
fn reader(h: isize, ds5: bool, slot: &'static AtomicU32, path: Vec<u16>) {
    let mut buf = [0u8; 1024];
    loop {
        let mut n = 0u32;
        if unsafe { ReadFile(h, buf.as_mut_ptr(), buf.len() as u32, &mut n, std::ptr::null_mut()) } == 0 {
            break;
        }
        if let Some(b) = decode(&buf[..n as usize], ds5) {
            slot.store(CONNECTED | b as u32, Ordering::Relaxed);
        }
    }
    unsafe { CloseHandle(h) };
    slot.store(0, Ordering::Relaxed);
    PADS.lock().unwrap().retain(|p| p.0 != path);
    crate::log!("mando de Sony desconectado");
}

/// Busca mandos nuevos y abre un lector para cada uno.
fn scan() {
    for path in hid_paths() {
        if PADS.lock().unwrap().iter().any(|p| p.0 == path) {
            continue;
        }
        unsafe {
            let h = CreateFileW(
                path.as_ptr(),
                GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_RW,
                std::ptr::null_mut(),
                OPEN_EXISTING,
                0,
                0,
            );
            if h == INVALID {
                continue;
            }
            let mut a = Attributes { size: size_of::<Attributes>() as u32, ..Default::default() };
            let ok = HidD_GetAttributes(h, &mut a) != 0 && a.vendor == SONY;
            let ds5 = DS5.contains(&a.product);
            if !ok || !(ds5 || DS4.contains(&a.product)) {
                CloseHandle(h);
                continue;
            }
            let slot: &'static AtomicU32 = Box::leak(Box::new(AtomicU32::new(0)));
            PADS.lock().unwrap().push((path.clone(), slot));
            crate::log!("mando de Sony conectado: {} ({:04x})", if ds5 { "DualSense" } else { "DualShock 4" }, a.product);
            let h = h as usize;
            std::thread::spawn(move || reader(h as isize, ds5, slot, path));
        }
    }
}

pub fn init() {
    std::thread::spawn(|| loop {
        scan();
        std::thread::sleep(std::time::Duration::from_secs(2));
    });
}

/// Los botones de los mandos de Sony conectados (que ya han mandado algún informe), en el orden en que aparecieron.
pub fn read() -> Vec<u16> {
    PADS.lock()
        .unwrap()
        .iter()
        .map(|p| p.1.load(Ordering::Relaxed))
        .filter(|v| v & CONNECTED != 0)
        .map(|v| v as u16)
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn informe_ds4() {
        // Sticks en el centro, cruceta suelta (8), ✕ pulsado; R1 y Options.
        let r = [0x01, 128, 128, 128, 128, 0x28, 0x22, 0, 0, 0];
        assert_eq!(decode(&r, false), Some(btn::CROSS | btn::R1 | btn::START));
        // Cruceta abajo-izquierda (5) y stick izquierdo arriba del todo.
        let r = [0x01, 128, 0, 128, 128, 0x05, 0, 0, 0, 0];
        assert_eq!(decode(&r, false), Some(btn::DOWN | btn::LEFT | btn::UP));
    }
}
