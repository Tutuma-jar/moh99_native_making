//! La ventana. De momento enseña la VRAM entera (1024×512, 15 bits por píxel), que es lo más útil mientras la GPU
//! se va escribiendo; cuando exista, se enseñará solo la zona de la pantalla (PutDispEnv).

use minifb::{Key, Window, WindowOptions};
use std::cell::RefCell;

pub const VRAM_W: usize = 1024;
pub const VRAM_H: usize = 512;

/// La VRAM de la GPU: 1 MB, píxeles de 16 bits (5-5-5 y el bit de máscara).
pub static mut VRAM: [u16; VRAM_W * VRAM_H] = [0; VRAM_W * VRAM_H];

thread_local! {
    static WINDOW: RefCell<Option<(Window, Vec<u32>)>> = const { RefCell::new(None) };
}

pub fn init() {
    let mut w = Window::new(
        "Medal of Honor (puerto nativo) - VRAM",
        VRAM_W,
        VRAM_H,
        WindowOptions { resize: true, ..WindowOptions::default() },
    )
    .expect("no puedo abrir la ventana");
    w.set_target_fps(0);
    WINDOW.with(|cell| *cell.borrow_mut() = Some((w, vec![0; VRAM_W * VRAM_H])));
}

/// Pinta la VRAM en la ventana y atiende sus eventos. Si se cierra, se acaba el programa.
pub fn present() {
    WINDOW.with(|cell| {
        let mut cell = cell.borrow_mut();
        let Some((w, buf)) = cell.as_mut() else { return };
        if !w.is_open() || w.is_key_down(Key::Escape) {
            crate::log!("ventana cerrada");
            std::process::exit(0);
        }
        let vram = unsafe { &*std::ptr::addr_of!(VRAM) };
        for (d, &p) in buf.iter_mut().zip(vram.iter()) {
            let c5to8 = |c: u16| ((c << 3) | (c >> 2)) as u32;
            let r = c5to8(p & 0x1F);
            let g = c5to8((p >> 5) & 0x1F);
            let b = c5to8((p >> 10) & 0x1F);
            *d = (r << 16) | (g << 8) | b;
        }
        let _ = w.update_with_buffer(buf, VRAM_W, VRAM_H);
    });
}
