//! Si el juego (o el motor) se cae, deja en el registro qué pasó y la pila, con nombres de función.

#[repr(C)]
struct ExceptionRecord {
    code: u32,
    flags: u32,
    record: *const ExceptionRecord,
    address: usize,
    nparams: u32,
    info: [usize; 15],
}

#[repr(C)]
struct ExceptionPointers {
    record: *const ExceptionRecord,
    context: *const u8,
}

extern "system" {
    fn AddVectoredExceptionHandler(first: u32, handler: unsafe extern "system" fn(*const ExceptionPointers) -> i32)
        -> usize;
}

const EXCEPTION_CONTINUE_SEARCH: i32 = 0;

unsafe extern "system" fn handler(p: *const ExceptionPointers) -> i32 {
    let r = &*(*p).record;
    #[cfg(target_arch = "x86")]
    if let Some(v) = low::handle(r, (*p).context as *mut u8) {
        return v;
    }
    let what = match r.code {
        0xC000_0005 => "acceso a memoria no válido",
        0xC000_001D => "instrucción no válida",
        0xC000_0094 => "división entera por cero",
        0xC000_00FD => "desbordamiento de pila",
        _ => return EXCEPTION_CONTINUE_SEARCH,
    };
    let extra = if r.code == 0xC000_0005 && r.nparams >= 2 {
        let op = match r.info[0] {
            0 => "leyendo",
            1 => "escribiendo",
            _ => "ejecutando",
        };
        format!(" ({op} {:#x})", r.info[1])
    } else {
        String::new()
    };
    crate::log!("CAÍDA: {what} en {:#x}{extra}", r.address);
    let n = TRACE_POS;
    if n > 0 {
        let last: Vec<String> =
            (n.saturating_sub(TRACE_LEN)..n).map(|i| format!("{:#x}", TRACE[i % TRACE_LEN])).collect();
        crate::log!("últimas funciones del juego (MOH_TRACE): {}", last.join(" "));
    }
    if r.code != 0xC000_00FD {
        crate::log!("{}", std::backtrace::Backtrace::force_capture());
    }
    dump_context((*p).context);
    EXCEPTION_CONTINUE_SEARCH
}

/// Lo de arriba de la pila, la cadena de EBP y los registros de un CONTEXT de x86: direcciones para
/// `llvm-symbolizer --obj=moh.exe` (o moh_engine.dll). Sirve aunque la pila no se deje recorrer (un salto a 0, por ejemplo).
#[allow(unused_variables)]
unsafe fn dump_context(ctx: *const u8) {
    #[cfg(target_arch = "x86")]
    {
        let esp = *(ctx.add(0xC4) as *const usize);
        let mut ebp = *(ctx.add(0xB4) as *const usize);
        let top: Vec<String> = (0..8).map(|i| format!("{:#x}", *((esp + i * 4) as *const usize))).collect();
        crate::log!("esp {esp:#x}: {}", top.join(" "));
        let mut chain = Vec::new();
        for _ in 0..32 {
            if ebp < esp || ebp & 3 != 0 || ebp - esp > 1 << 20 {
                break;
            }
            chain.push(format!("{:#x}", *((ebp + 4) as *const usize)));
            ebp = *(ebp as *const usize);
        }
        crate::log!("retornos (ebp): {}", chain.join(" "));
        // Y lo que en la pila parece una dirección de retorno al código (heurístico).
        let text = text_ranges();
        let text = |v: &usize| text.iter().any(|r| r.contains(v));
        let below: Vec<String> = (1..=96usize)
            .rev()
            .map(|i| *((esp - i * 4) as *const usize))
            .filter(text)
            .map(|v| format!("{v:#x}"))
            .collect();
        crate::log!("código bajo esp (marcos recién dejados): {}", below.join(" "));
        let regs: Vec<String> = [("eip", 0xB8), ("edi", 0x9C), ("esi", 0xA0), ("ebx", 0xA4), ("edx", 0xA8), ("ecx", 0xAC), ("eax", 0xB0)]
            .iter()
            .map(|(n, o)| format!("{n} {:#x}", *(ctx.add(*o) as *const usize)))
            .collect();
        crate::log!("{}", regs.join(" "));
        let cand: Vec<String> = (0..1024)
            .map(|i| *((esp + i * 4) as *const usize))
            .filter(text)
            .map(|v| format!("{v:#x}"))
            .collect();
        crate::log!("¿retornos? (pila): {}", cand.join(" "));
    }
}

/// El código del juego (moh.exe) y el del motor (moh_engine.dll).
fn text_ranges() -> [std::ops::Range<usize>; 2] {
    extern "C" {
        static __ImageBase: u8;
    }
    #[link(name = "kernel32")]
    extern "system" {
        fn GetModuleHandleW(name: *const u16) -> usize;
    }
    unsafe { [text_range(GetModuleHandleW(std::ptr::null())), text_range(std::ptr::addr_of!(__ImageBase) as usize)] }
}

/// La sección .text de un módulo, por sus cabeceras PE.
fn text_range(base: usize) -> std::ops::Range<usize> {
    unsafe {
        let pe = base + *((base + 0x3C) as *const u32) as usize;
        let nsec = *((pe + 6) as *const u16) as usize;
        let opt = *((pe + 20) as *const u16) as usize;
        let sec = pe + 24 + opt;
        for i in 0..nsec {
            let s = sec + i * 40;
            let name = std::slice::from_raw_parts(s as *const u8, 8);
            if name.starts_with(b".text") {
                let size = *((s + 8) as *const u32) as usize;
                let va = *((s + 12) as *const u32) as usize;
                return base + va..base + va + size;
            }
        }
        0..0
    }
}

const TRACE_LEN: usize = 64;
static mut TRACE: [usize; TRACE_LEN] = [0; TRACE_LEN];
static mut TRACE_POS: usize = 0;

/// Con MOH_TRACE=1 al compilar, clang pone una llamada a esto al entrar en cada función del C del juego.
#[no_mangle]
pub unsafe extern "C" fn __cyg_profile_func_enter(f: usize, _site: usize) {
    TRACE[TRACE_POS % TRACE_LEN] = f;
    TRACE_POS += 1;
}

#[no_mangle]
pub extern "C" fn __cyg_profile_func_exit(_f: usize, _site: usize) {}

pub fn init() {
    unsafe {
        AddVectoredExceptionHandler(1, handler);
    }
    start_watchdog();
}

// El vigilante: si el juego pasa 5 s sin llamar a VSync, se ha colgado (o espera algo que el puerto no le da). Para el
// hilo del juego un momento y deja en el registro dónde está, como el informe de caídas.

#[repr(C, align(16))]
struct Context([u8; 0x2CC]);

extern "system" {
    fn GetCurrentThreadId() -> u32;
    fn OpenThread(access: u32, inherit: i32, id: u32) -> usize;
    fn SuspendThread(h: usize) -> u32;
    fn ResumeThread(h: usize) -> u32;
    fn GetThreadContext(h: usize, ctx: *mut Context) -> i32;
}

const THREAD_ALL_ACCESS: u32 = 0x001F_FFFF;
const CONTEXT_FULL_X86: u32 = 0x0001_0007;
const STALL: std::time::Duration = std::time::Duration::from_secs(5);

fn start_watchdog() {
    let id = unsafe { GetCurrentThreadId() };
    let h = unsafe { OpenThread(THREAD_ALL_ACCESS, 0, id) };
    if h == 0 {
        return;
    }
    std::thread::spawn(move || {
        let mut last = crate::psx::sys::vsync_count();
        let mut since = std::time::Instant::now();
        let mut reported = false;
        loop {
            std::thread::sleep(std::time::Duration::from_millis(500));
            let now = crate::psx::sys::vsync_count();
            // Esperar al otro PC en red, o en la sala, no es un cuelgue.
            if now != last || crate::net::waiting() || crate::lobby::open() {
                last = now;
                since = std::time::Instant::now();
                reported = false;
            } else if !reported && since.elapsed() >= STALL {
                reported = true;
                unsafe {
                    SuspendThread(h);
                    let mut ctx = Context([0; 0x2CC]);
                    (&mut ctx.0[..4]).copy_from_slice(&CONTEXT_FULL_X86.to_le_bytes());
                    if GetThreadContext(h, &mut ctx) != 0 {
                        crate::log!("COLGADO: {} s sin VSync (fotograma de vídeo {now})", STALL.as_secs());
                        dump_context(ctx.0.as_ptr());
                    }
                    ResumeThread(h);
                }
            }
        }
    });
}

/// La memoria baja de la PS1. El juego original a veces usa como objeto algo que no lo es (NULL, o un número pequeño
/// como 4) y lee o escribe unos bytes más allá: en la consola eso cae en los primeros 64 KB de la RAM, que existen, y
/// no pasa nada; en Windows esas direcciones no se pueden tocar y era una caída. Cuando el código del juego (moh.exe,
/// no el motor) toca una dirección por debajo de 0x10000 a través de un registro, ese registro apunta un momento a
/// `RAM`, una copia de esa memoria, se ejecuta la instrucción paso a paso y se deja como estaba (salvo que la propia
/// instrucción lo haya cambiado). Cada sitio se anota una vez en el registro.
#[cfg(target_arch = "x86")]
pub mod low {
    use super::ExceptionRecord;
    use iced_x86::{Decoder, DecoderOptions, OpKind, Register};
    use std::cell::Cell;

    const LIMIT: usize = 0x10000;
    const EXCEPTION_CONTINUE_EXECUTION: i32 = -1;
    const SINGLE_STEP: u32 = 0x8000_0004;
    const TRAP: u32 = 0x100;

    #[repr(C, align(16))]
    struct Ram([u8; LIMIT + 0x100]);
    static mut RAM: Ram = Ram([0; LIMIT + 0x100]);

    /// La copia de la memoria baja: es estado del juego (replay.rs la compara y la graba, savestate.rs la guarda para
    /// el rollback).
    pub fn ram() -> &'static [u8] {
        unsafe { &(*std::ptr::addr_of!(RAM)).0 }
    }

    thread_local! {
        /// El registro desviado (desplazamiento en el CONTEXT), su valor antes y el que se le puso.
        static PENDING: Cell<Option<(usize, u32, u32)>> = const { Cell::new(None) };
    }
    static SEEN: std::sync::Mutex<Vec<usize>> = std::sync::Mutex::new(Vec::new());

    fn slot(r: Register) -> Option<usize> {
        Some(match r {
            Register::EAX => 0xB0,
            Register::ECX => 0xAC,
            Register::EDX => 0xA8,
            Register::EBX => 0xA4,
            Register::ESI => 0xA0,
            Register::EDI => 0x9C,
            Register::EBP => 0xB4,
            _ => return None,
        })
    }

    pub(super) unsafe fn handle(r: &ExceptionRecord, ctx: *mut u8) -> Option<i32> {
        let reg = |off: usize| ctx.add(off) as *mut u32;
        let eflags = reg(0xC0);
        if r.code == SINGLE_STEP {
            let (off, before, set) = PENDING.with(|p| p.take())?;
            if *reg(off) == set {
                *reg(off) = before;
            }
            *eflags &= !TRAP;
            return Some(EXCEPTION_CONTINUE_EXECUTION);
        }
        if r.code != 0xC000_0005 || r.nparams < 2 || r.info[1] >= LIMIT || r.info[0] > 1 {
            return None;
        }
        let eip = *reg(0xB8) as usize;
        if !super::text_ranges()[0].contains(&eip) || PENDING.with(|p| p.get()).is_some() {
            return None;
        }
        let code = std::slice::from_raw_parts(eip as *const u8, 15);
        let ins = Decoder::with_ip(32, code, eip as u64, DecoderOptions::NONE).decode();
        if ins.is_invalid()
            || ins.has_rep_prefix()
            || ins.has_repne_prefix()
            || !(0..ins.op_count()).any(|i| ins.op_kind(i) == OpKind::Memory)
        {
            return None;
        }
        // El registro que lleva la dirección pequeña: la base, o el índice (con su escala) si no hay base.
        let base = std::ptr::addr_of!(RAM) as u32;
        let (off, delta) = match (slot(ins.memory_base()), slot(ins.memory_index())) {
            (Some(o), _) => (o, base),
            (None, Some(o)) => (o, base / ins.memory_index_scale()),
            _ => return None,
        };
        let before = *reg(off);
        let set = before.wrapping_add(delta);
        *reg(off) = set;
        *eflags |= TRAP;
        PENDING.with(|p| p.set(Some((off, before, set))));
        if let Ok(mut seen) = SEEN.lock() {
            if !seen.contains(&eip) {
                seen.push(eip);
                let op = if r.info[0] == 1 { "escribiendo" } else { "leyendo" };
                crate::log!(
                    "MEMORIA BAJA: el juego en {eip:#x} {op} {:#x}, como en la PS1 (llvm-symbolizer --obj=moh.exe {eip:#x})",
                    r.info[1]
                );
            }
        }
        Some(EXCEPTION_CONTINUE_EXECUTION)
    }
}
