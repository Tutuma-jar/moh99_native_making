//! Lo que se pasan moh.exe y moh_gfx.dll: tipos `repr(C)` y la versión de la interfaz. moh.exe lo incluye con
//! `#[path]` (src/gfx.rs), así que los dos lados ven las mismas definiciones.

/// Sube cuando cambia cualquier cosa de este archivo o de las funciones exportadas: moh.exe no carga una DLL de otra.
pub const API_VERSION: u32 = 6;

/// Cómo se pinta una primitiva: lo que la GPU tenía puesto al recibirla.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Mode {
    /// Área de dibujo, inclusiva: x1, y1, x2, y2.
    pub area: [i32; 4],
    /// Con textura (0/1).
    pub textured: u32,
    /// CLUT (como en la primitiva).
    pub clut: u32,
    /// Página de textura: esquina en la VRAM.
    pub tpx: i32,
    pub tpy: i32,
    /// 0 4 bits, 1 8, 2 15.
    pub depth: u32,
    /// Palabra E2 (sin la orden): máscara x, y y desplazamiento x, y, de 5 bits cada uno.
    pub win: u32,
    /// Semitransparencia: el modo (0-3), o -1 si no tiene.
    pub semi: i32,
    /// Textura sin modular por el color (0/1).
    pub raw: u32,
    /// 2D con el panorámico puesto (0/1): se estrecha a 3/4 para que, estirada la imagen a 16:9, guarde su proporción.
    pub hud: u32,
    /// Con búfer de profundidad: la entrada de la tabla de ordenación (2-0x1FD, lo 3D del escenario, con la profundidad
    /// de todos sus vértices), o -1 si va solo por el orden de la tabla (cielo, arma, marcador, 2D).
    pub zbuf: i32,
    /// Niebla por píxel: la fracción hacia `fog_color` a la profundidad z (la `w` de los vértices) es
    /// a + b / z + c · z, entre 0 y 1, y se aplica al color de los vértices (que vienen sin niebla).
    pub fog: [f32; 3],
    /// 0x00BBGGRR; el bit 24, con niebla por píxel.
    pub fog_color: u32,
    /// Una luz puntual (el fogonazo de un disparo): posición en el espacio de la cámara (la `c` de los vértices) y
    /// fuerza; 0, sin luz.
    pub light: [f32; 4],
}

/// Un vértice de la consola: posición (ya con el desplazamiento), color 0x00BBGGRR y coordenadas de textura. `w`, la
/// profundidad con la que se interpola la textura (corrección de perspectiva); 1 en todos, interpolación lineal como
/// en la consola.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Vert {
    pub x: f32,
    pub y: f32,
    pub color: u32,
    pub u: f32,
    pub v: f32,
    pub w: f32,
    /// Posición en el espacio de la cámara (para la luz de `Mode::light`); da igual sin ella.
    pub c: [f32; 3],
}

/// Qué enseñar: la zona de pantalla (en píxeles de la VRAM de la consola), o la VRAM entera.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Show {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub rgb24: u32,
    pub enabled: u32,
    pub vram: u32,
    /// Panorámico: la imagen se estira a 16:9.
    pub wide: u32,
}

/// Lo que moh.exe le da a la DLL al abrirla.
#[repr(C)]
pub struct Init {
    pub version: u32,
    /// La ventana (HWND) y su instancia (HINSTANCE).
    pub hwnd: isize,
    pub hinstance: isize,
    pub scale: u32,
    /// La VRAM de la consola (1024×512 de 16 bits) y el mapa de sus filas cambiadas (un bit por fila), que la DLL
    /// pone a cero al subirlas.
    pub vram: *const u16,
    pub dirty: *mut u64,
    /// Para escribir en moh.log (texto UTF-8, sin salto de línea).
    pub log: extern "C" fn(*const u8, usize),
}

pub const VRAM_W: usize = 1024;
pub const VRAM_H: usize = 512;
