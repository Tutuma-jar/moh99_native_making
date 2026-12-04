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
    // Si la pila no se deja recorrer (un salto a 0, por ejemplo), al menos lo de arriba de la pila y la cadena de EBP:
    // direcciones para `llvm-symbolizer --obj=moh.exe`.
    #[cfg(target_arch = "x86")]
    {
        let ctx = (*p).context;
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
        let text = text_range();
        let below: Vec<String> = (1..=96usize)
            .rev()
            .map(|i| *((esp - i * 4) as *const usize))
            .filter(|v| text.contains(v))
            .map(|v| format!("{v:#x}"))
            .collect();
        crate::log!("código bajo esp (marcos recién dejados): {}", below.join(" "));
        let regs: Vec<String> = [("edi", 0x9C), ("esi", 0xA0), ("ebx", 0xA4), ("edx", 0xA8), ("ecx", 0xAC), ("eax", 0xB0)]
            .iter()
            .map(|(n, o)| format!("{n} {:#x}", *(ctx.add(*o) as *const usize)))
            .collect();
        crate::log!("{}", regs.join(" "));
        let cand: Vec<String> = (0..1024)
            .map(|i| *((esp + i * 4) as *const usize))
            .filter(|v| text.contains(v))
            .map(|v| format!("{v:#x}"))
            .collect();
        crate::log!("¿retornos? (pila): {}", cand.join(" "));
    }
    EXCEPTION_CONTINUE_SEARCH
}

/// El código del ejecutable (la sección .text, por las cabeceras PE).
fn text_range() -> std::ops::Range<usize> {
    extern "C" {
        static __ImageBase: u8;
    }
    unsafe {
        let base = std::ptr::addr_of!(__ImageBase) as usize;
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
}
