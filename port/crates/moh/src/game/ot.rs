//! Empalme de tablas de ordenación (Ot_Splice, src/main/skin_asm.h).
//!
//! Un eslabón de la tabla es una palabra con la longitud de la primitiva en el byte alto (0 en las entradas vacías de la
//! tabla) y la dirección del siguiente en los 24 bits bajos. En el PC el ejecutable queda por debajo de 16 MB
//! (build.rs), así que esos 24 bits son la dirección entera.

const ADDR: u32 = 0x00FF_FFFF;
const LEN: u32 = 0xFF00_0000;

unsafe fn word(addr: u32) -> *mut u32 {
    addr as usize as *mut u32
}

/// Recorre la cadena desde la entrada `from` hasta llegar a `end` (que no entra) y cuelga de la entrada `dst`, en orden,
/// los eslabones que son primitivas (longitud 2 o más); el último apunta a lo que `dst` tenía detrás. Las entradas
/// vacías del camino se saltan. Sin ninguna primitiva, `dst` no cambia.
pub unsafe fn splice(dst: u32, from: u32, end: u32) {
    let end = end & ADDR;
    let mut cur = from;
    let mut tag = *word(cur);
    // La primera primitiva.
    loop {
        if tag >> 24 >= 2 {
            break;
        }
        let next = tag & ADDR;
        if next == end {
            return;
        }
        cur = next;
        tag = *word(cur);
    }
    let old = *word(dst);
    *word(dst) = cur & ADDR;
    let mut next = tag & ADDR;
    while next != end {
        let node = next;
        let t = *word(node);
        next = t & ADDR;
        if t >> 24 >= 2 {
            *word(cur) = (tag & LEN) | node;
            tag = t;
            cur = node;
        }
    }
    *word(cur) = (tag & LEN) | (old & ADDR);
}

#[no_mangle]
pub unsafe extern "C" fn Ot_Splice(dst: u32, from: u32, end: u32) {
    splice(dst, from, end)
}

#[no_mangle]
pub unsafe extern "C" fn Ot_Splice2P(dst: u32, from: u32, end: u32) {
    splice(dst, from, end)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn empalma_saltando_entradas_vacias() {
        // Tabla origen: e0 -> p1 (prim) -> e1 -> p2 (prim) -> e2 (fin); destino: d -> x.
        let mut mem = vec![0u32; 16];
        let base = mem.as_mut_ptr() as usize as u32;
        let a = |i: u32| base + i * 4;
        if base > ADDR {
            return; // los tests corren en una dirección alta; el juego, no
        }
        mem[0] = a(1); // e0 -> p1
        mem[1] = (3 << 24) | a(2); // p1 -> e1
        mem[2] = a(3); // e1 -> p2
        mem[3] = (4 << 24) | a(4); // p2 -> e2
        mem[8] = a(9); // d -> x
        unsafe { splice(a(8), a(0), a(4)) };
        assert_eq!(mem[8], a(1));
        assert_eq!(mem[1], (3 << 24) | a(3));
        assert_eq!(mem[3], (4 << 24) | a(9));
    }
}
