//! Partidas a dos jugadores sin los menús de la consola: la configuración (escenario, límite, personajes y juegos de
//! armas) se pone directamente en la memoria del juego y `main` (src/main/main_text2.c, con PORT) carga LEVEL2P. Al
//! acabar la partida, `main` vuelve a preguntar.
//!
//! - `MOH_MATCH=escenario,límite,personaje1,personaje2,armas1[,armas2]` juega esa partida, una y otra vez (para
//!   pruebas y grabaciones; en red vale la del anfitrión).
//! - `MOH_LOBBY=1`: la sala de espera, dos pantallas propias hechas con gráficos de los menús originales.
//!   1. El tablón de uniformes: cada jugador elige su personaje y su juego de armas. ↑↓ elige qué cambiar, ←→ lo
//!      cambia y X (o Start) dice que se está listo.
//!   2. Con los dos listos, el tablón de opciones con los siete mapas: cada jugador vota uno (flechas y X; círculo
//!      quita el voto) y el anfitrión (o el jugador 1, en un solo PC) elige además el límite, debajo. Con los dos
//!      votos, se juega el mapa votado o, si no coinciden, uno de los dos a suertes.
//!   En red, el anfitrión enseña la primera ya mientras espera a que alguien se una, con su IP; las elecciones van por
//!   la conexión del saludo (net.rs) y el anfitrión decide cuándo se pasa de una a otra y la partida.
//!   La sala se pinta en la VRAM, que se guarda antes y se devuelve tal cual después: el juego no la ve.
//! - La configuración de cada partida va en la grabación (replay.rs), así que una repetición juega las mismas.
//!
//! Lo que la shell deja en la memoria al salir hacia LEVEL2P (`Opts_SetDefaults` y `Opts_NewGame` en el primer arranque,
//! `Game_SetLaunch` y `Shell_Exit`, src/shell/shell_main.c) se pone aquí a mano, con los desplazamientos de `GameOpts`
//! de src/shell/shell.h.

/// Una partida: los índices son los de las opciones de la shell.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Match {
    /// Escenario (0 a 6: follow, short, tail, trouble, castle, game, site), `g_MultStage`.
    pub stage: u8,
    /// Límite (0 a 7: 2, 5, 10 y 21 minutos, sin límite, 3, 10 y 21 bajas), `g_MultLimit`.
    pub limit: u8,
    /// Personaje de cada jugador (0 a 27), `g_MultChar1/2`.
    pub chars: [u8; 2],
    /// Juego de armas de cada jugador (0 a 4), `g_MultWeapons` (el del jugador 2, `port_weapons2`).
    pub weapons: [u8; 2],
}

pub const STAGES: u8 = 7;
pub const LIMITS: u8 = 8;
pub const CHARS: u8 = 28;
pub const WEAPON_SETS: u8 = 5;

impl Match {
    pub fn to_bytes(self) -> [u8; 8] {
        [self.stage, self.limit, self.chars[0], self.chars[1], self.weapons[0], self.weapons[1], 0, 0]
    }

    pub fn from_bytes(b: &[u8]) -> Option<Match> {
        let m = Match { stage: b[0], limit: b[1], chars: [b[2], b[3]], weapons: [b[4], b[5]] };
        m.valid().then_some(m)
    }

    pub fn valid(&self) -> bool {
        self.stage < STAGES
            && self.limit < LIMITS
            && self.chars.iter().all(|&c| c < CHARS)
            && self.weapons.iter().all(|&w| w < WEAPON_SETS)
    }

    /// `MOH_MATCH`: «escenario,límite,personaje1,personaje2,armas1[,armas2]».
    pub fn parse(s: &str) -> Option<Match> {
        let v: Vec<u8> = s.split(',').map(|x| x.trim().parse().ok()).collect::<Option<_>>()?;
        if v.len() != 5 && v.len() != 6 {
            return None;
        }
        let m = Match { stage: v[0], limit: v[1], chars: [v[2], v[3]], weapons: [v[4], *v.get(5).unwrap_or(&v[4])] };
        m.valid().then_some(m)
    }
}

extern "C" {
    static mut g_GameOpts: [u8; 0x780];
    static mut g_MultLimit: i32;
    static mut g_MultWeapons: i32;
    static mut g_MultStage: i32;
    static mut g_MultChar1: i32;
    static mut g_MultChar2: i32;
    static mut g_LaunchMode: i32;
    static mut g_LoadBarR: u8;
    static mut g_LoadBarG: u8;
    static mut g_LoadBarB: u8;
}

/// El juego de armas del jugador 2 de la partida en curso (src/level/load_scene.c, con PORT).
static mut WEAPONS2: i32 = -1; // -1: el mismo que el jugador 1 (partida desde los menús)

#[no_mangle]
pub extern "C" fn port_weapons2() -> i32 {
    unsafe { WEAPONS2 }
}

/// Las opciones con las que la shell sale en el primer arranque, y la partida `m`.
unsafe fn apply(m: Match) {
    let o = &mut *std::ptr::addr_of_mut!(g_GameOpts);
    let w32 = |o: &mut [u8; 0x780], off: usize, v: i32| o[off..off + 4].copy_from_slice(&v.to_le_bytes());
    o.fill(0);
    w32(o, 0x78, 0x7F); // unlocked
    w32(o, 0x7C, 0x1F); // mpStages
    w32(o, 0x80, 4); // musicVolume
    w32(o, 0x88, 4); // sfxVolume
    w32(o, 0x94, 0xB); // mission: la 11, multijugador
                       // level: el nivel de LEVEL2P de cada escenario (main, src/main/main_text2.c).
    w32(o, 0x98, [3, 1, 2, 5, 4, 0, 6][m.stage as usize]);
    w32(o, 0x9C, 5); // lives
    for (off, v) in [(0xE0, 1), (0xE4, 1), (0xF4, 1), (0xF8, 1), (0x108, 1), (0x10C, 1)] {
        w32(o, off, v); // apuntado automático, vibración y esquema de control de los dos
    }
    o[0x113] = 1; // p1DualShock
    o[0x128] = 1; // p2DualShock
                  // La calibración de los cuatro sticks (Calib_ResetRange): centro y esquinas.
    for base in [0x114, 0x11E, 0x129, 0x133] {
        o[base..base + 10].copy_from_slice(&[0x80, 0x80, 0, 0, 0xFF, 0, 0xFF, 0xFF, 0, 0xFF]);
    }
    // Para probar: trucos encendidos (GameOpts.cheatsOn, bits CHEAT_* de src/level/level.h; 0x40, munición).
    if let Some(v) =
        std::env::var("MOH_CHEATS").ok().and_then(|v| i32::from_str_radix(v.trim_start_matches("0x"), 16).ok())
    {
        w32(o, 0xD8, v);
    }
    g_MultStage = m.stage as i32;
    g_MultLimit = m.limit as i32;
    g_MultChar1 = m.chars[0] as i32;
    g_MultChar2 = m.chars[1] as i32;
    g_MultWeapons = m.weapons[0] as i32;
    WEAPONS2 = m.weapons[1] as i32;
    g_LaunchMode = 2; // LAUNCH_MULTI
    g_LoadBarR = 0x98;
    g_LoadBarG = 0x50;
    g_LoadBarB = 0x20;
}

/// La partida que toca ahora, si se juega sin los menús.
fn next() -> Option<Match> {
    if let Some(r) = crate::replay::next_match() {
        return r;
    }
    if std::env::var("MOH_LOBBY").is_ok_and(|v| v != "0" && !v.is_empty()) {
        return Some(run());
    }
    let m = std::env::var("MOH_MATCH").ok().filter(|v| !v.is_empty())?;
    match Match::parse(&m) {
        Some(m) => Some(m),
        None => {
            crate::log!("MOH_MATCH: «{m}» no vale (escenario 0-6, límite 0-7, personajes 0-27, armas 0-4)");
            std::process::exit(2);
        }
    }
}

/// Para `main`, antes de cargar la shell: 1 si en vez de la shell se juega una partida a dos (ya puesta en la memoria
/// del juego).
#[no_mangle]
pub extern "C" fn port_match_next() -> i32 {
    let Some(m) = next() else { return 0 };
    crate::log!("partida: {m:?}");
    crate::replay::record_match(m);
    unsafe { apply(m) };
    1
}

// ---------------------------------------------------------------------------------------------------------------
// La sala de espera.

use crate::assets::Image;
use crate::psx::pad::btn;
use crate::sfx;
use std::collections::HashMap;
use std::time::{Duration, Instant};

pub(crate) const W: usize = 512;
pub(crate) const H: usize = 240;
/// Tinta de lo que se escribe en el tablón.
pub(crate) const INK: u32 = 0x2A2418;
/// Color del cursor de cada jugador.
pub(crate) const CURSOR: [u32; 2] = [0xF0C030, 0x40C8F0];
/// Letras claras, sobre la madera.
pub(crate) const LIGHT: u32 = 0xEADFC0;

/// Los gráficos, del disco.
pub(crate) struct Art {
    bg: Image,
    /// El tablón de opciones, vacío: el fondo de la votación de mapa (y del menú, menu.rs).
    pub(crate) vote_bg: Image,
    /// Retrato de cada personaje (por su índice de `g_CharNames`).
    portraits: Vec<Option<Image>>,
    weapons: Vec<Image>,
    limits: Vec<Image>,
    stages: Vec<Image>,
    glyphs: HashMap<char, Image>,
    done: Image,
}

fn rot_cw(i: &Image) -> Image {
    let mut px = vec![0; i.w * i.h];
    for y in 0..i.w {
        for x in 0..i.h {
            px[y * i.h + x] = i.px[(i.h - 1 - x) * i.w + y];
        }
    }
    Image { w: i.h, h: i.w, px }
}

/// Reduce (o amplía) a `w`×`h` con la media de lo que cubre cada píxel.
fn scale(i: &Image, w: usize, h: usize) -> Image {
    let mut px = Vec::with_capacity(w * h);
    for y in 0..h {
        let (y0, y1) = (y * i.h / h, ((y + 1) * i.h / h).max(y * i.h / h + 1));
        for x in 0..w {
            let (x0, x1) = (x * i.w / w, ((x + 1) * i.w / w).max(x * i.w / w + 1));
            let (mut a, mut r, mut g, mut b, mut n) = (0u32, 0u32, 0u32, 0u32, 0u32);
            for sy in y0..y1.min(i.h) {
                for sx in x0..x1.min(i.w) {
                    let p = i.px[sy * i.w + sx];
                    let pa = p >> 24;
                    a += pa;
                    r += (p >> 16 & 0xFF) * pa;
                    g += (p >> 8 & 0xFF) * pa;
                    b += (p & 0xFF) * pa;
                    n += 1;
                }
            }
            px.push(if a == 0 { 0 } else { (a / n) << 24 | (r / a) << 16 | (g / a) << 8 | b / a });
        }
    }
    Image { w, h, px }
}

/// Las letras de la pantalla de carga, oscuras sobre azul claro, como tinta sobre transparente.
fn ink(i: &Image) -> Image {
    let px =
        i.px.iter()
            .map(|&p| {
                let l = ((p >> 16 & 0xFF) + (p >> 8 & 0xFF) + (p & 0xFF)) as i32 / 3;
                let a = ((170 - l) * 255 / 120).clamp(0, 255) as u32;
                if p >> 24 == 0 {
                    0
                } else {
                    a << 24 | INK
                }
            })
            .collect();
    Image { w: i.w, h: i.h, px }
}

fn levenshtein(a: &str, b: &str) -> usize {
    let b: Vec<char> = b.chars().collect();
    let mut row: Vec<usize> = (0..=b.len()).collect();
    for (i, ca) in a.chars().enumerate() {
        let mut prev = row[0];
        row[0] = i + 1;
        for j in 0..b.len() {
            let cur = row[j + 1];
            row[j + 1] = (row[j + 1] + 1).min(row[j] + 1).min(prev + (ca != b[j]) as usize);
            prev = cur;
        }
    }
    row[b.len()]
}

extern "C" {
    /// Los nombres de los personajes de LEVEL2P (punteros a sus cadenas).
    static level2p__g_CharNames: [u32; 29];
}

fn char_name(i: usize) -> String {
    unsafe {
        let p = level2p__g_CharNames[i] as *const std::ffi::c_char;
        if p.is_null() {
            return String::new();
        }
        std::ffi::CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}

impl Art {
    fn load() -> Art {
        let mut unif: HashMap<String, Image> = crate::assets::rsc_images("DATA\\SCR2\\MUNIF.RSC").into_iter().collect();
        let opt: HashMap<String, Image> = crate::assets::rsc_images("DATA\\SCR2\\MMULTOPT.RSC").into_iter().collect();
        let load: HashMap<String, Image> = crate::assets::rsc_images("DATA\\SCR1\\MLOAD.RSC").into_iter().collect();
        let get = |m: &HashMap<String, Image>, k: &str| {
            m.get(k).cloned().unwrap_or_else(|| {
                crate::log!("sala: falta la imagen {k}");
                Image { w: 1, h: 1, px: vec![0] }
            })
        };
        // El tablón de los uniformes, sin sus instrucciones: se tapan con trozos del tablón vacío de entre los marcos.
        let mut bg = Image { w: W, h: H, px: vec![0xFF00_0000; W * H] };
        blit(&mut bg.px, &get(&unif, "left"), 0, 0);
        blit(&mut bg.px, &get(&unif, "right"), 256, 0);
        // La textura, del hueco de entre los marcos, sin su color medio; la luz, la de cada columna justo encima.
        let (sx0, sw, sy0, sh) = (256usize, 48usize, 64usize, 48usize);
        let ch = |p: u32, s: u32| (p >> s & 0xFF) as i32;
        let mut mean = [0i32; 3];
        for y in sy0..sy0 + sh {
            for x in sx0..sx0 + sw {
                for (k, s) in [16, 8, 0].into_iter().enumerate() {
                    mean[k] += ch(bg.px[y * W + x], s);
                }
            }
        }
        mean.iter_mut().for_each(|m| *m /= (sw * sh) as i32);
        for x in 118..452 {
            let mut base = [0i32; 3];
            for y in 159..163 {
                for (k, s) in [16, 8, 0].into_iter().enumerate() {
                    base[k] += ch(bg.px[y * W + x], s);
                }
            }
            for y in 163..210 {
                let src = bg.px[(sy0 + (y - 163) % sh) * W + sx0 + (x - 118) % sw];
                let mut out = 0xFF00_0000u32;
                for (k, s) in [16, 8, 0].into_iter().enumerate() {
                    out |= ((base[k] / 4 + ch(src, s) - mean[k]).clamp(0, 255) as u32) << s;
                }
                bg.px[y * W + x] = out;
            }
        }
        let names: Vec<String> = unif
            .keys()
            .filter(|k| !["left", "right", "strip", "player1", "player2"].contains(&k.as_str()))
            .cloned()
            .collect();
        let portraits = (0..CHARS as usize)
            .map(|i| {
                let n: String =
                    char_name(i).chars().filter(|c| c.is_ascii_alphabetic()).collect::<String>().to_ascii_lowercase();
                let best = names.iter().min_by_key(|k| levenshtein(&n, k))?;
                crate::log!("sala: personaje {i} «{}» → {best}", char_name(i));
                unif.remove(best).map(|p| scale(&p, 92, 92))
            })
            .collect();
        let weapons = ["weap01", "weap09", "weap12", "weap15", "weap17"]
            .iter()
            .map(|k| scale(&rot_cw(&get(&opt, k)), 88, 37))
            .collect();
        let limits = ["2minmtch", "5minmtch", "10minmtc", "21minmtc", "unlimit", "3wins", "10wins", "21wins"]
            .iter()
            .map(|k| get(&opt, k))
            .collect();
        // Los mapas, todos apaisados (dos vienen de pie, girados a la izquierda).
        let stages = ["follow", "short", "tail", "trouble", "castle", "game", "site"]
            .iter()
            .map(|k| {
                let i = get(&opt, k);
                let i = if i.h > i.w { rot_cw(&i) } else { i };
                scale(&i, CARD_W as usize, CARD_H as usize)
            })
            .collect();
        // El tablón de opciones sin nada dentro: el rótulo verde sin su texto (cada fila, con el color de su derecha) y
        // el interior tapado con madera lisa de debajo del panel de armas, en espejo para que no se vean las juntas.
        let mut vote_bg = Image { w: W, h: H, px: vec![0xFF00_0000; W * H] };
        blit(&mut vote_bg.px, &get(&opt, "left"), 0, 0);
        blit(&mut vote_bg.px, &get(&opt, "right"), 256, 0);
        for y in 24..44 {
            let v = vote_bg.px[y * W + 420];
            for x in 14..498 {
                vote_bg.px[y * W + x] = v;
            }
        }
        let (tx, ty, tw, th) = (16usize, 180usize, 80usize, 48usize);
        let tile: Vec<u32> = (0..th * tw).map(|k| vote_bg.px[(ty + k / tw) * W + tx + k % tw]).collect();
        for y in 44..233 {
            for x in 13..500 {
                let (i, j) = ((x - 13) % (2 * tw), (y - 44) % (2 * th));
                let i = if i < tw { i } else { 2 * tw - 1 - i };
                let j = if j < th { j } else { 2 * th - 1 - j };
                vote_bg.px[y * W + x] = tile[j * tw + i];
            }
        }
        let mut glyphs = HashMap::new();
        for c in ('a'..='z').chain('0'..='9').chain(['!']) {
            if let Some(i) = load.get(&c.to_string()) {
                glyphs.insert(c, ink(i));
            }
        }
        Art { bg, vote_bg, portraits, weapons, limits, stages, glyphs, done: get(&load, "done") }
    }
}

pub(crate) fn blit(c: &mut [u32], i: &Image, x: i32, y: i32) {
    for sy in 0..i.h as i32 {
        let dy = y + sy;
        if !(0..H as i32).contains(&dy) {
            continue;
        }
        for sx in 0..i.w as i32 {
            let dx = x + sx;
            if !(0..W as i32).contains(&dx) {
                continue;
            }
            let p = i.px[(sy * i.w as i32 + sx) as usize];
            let a = p >> 24;
            let d = &mut c[(dy * W as i32 + dx) as usize];
            if a == 255 {
                *d = p;
            } else if a > 0 {
                let mix = |s: u32| ((p >> s & 0xFF) * a + (*d >> s & 0xFF) * (255 - a)) / 255;
                *d = 0xFF00_0000 | mix(16) << 16 | mix(8) << 8 | mix(0);
            }
        }
    }
}

pub(crate) fn fill(c: &mut [u32], x: i32, y: i32, w: i32, h: i32, color: u32) {
    for yy in y.max(0)..(y + h).min(H as i32) {
        for xx in x.max(0)..(x + w).min(W as i32) {
            c[(yy * W as i32 + xx) as usize] = 0xFF00_0000 | color;
        }
    }
}

pub(crate) fn frame(c: &mut [u32], (x, y, w, h): (i32, i32, i32, i32), t: i32, color: u32) {
    fill(c, x - t, y - t, w + 2 * t, t, color);
    fill(c, x - t, y + h, w + 2 * t, t, color);
    fill(c, x - t, y, t, h, color);
    fill(c, x + w, y, t, h, color);
}

/// Las letras con tilde, sin ella (la letra del disco no las tiene).
fn fold(ch: char) -> char {
    match ch.to_lowercase().next().unwrap_or(ch) {
        'á' | 'à' | 'ä' | 'â' => 'a',
        'é' | 'è' | 'ë' | 'ê' => 'e',
        'í' | 'ì' | 'ï' | 'î' => 'i',
        'ó' | 'ò' | 'ö' | 'ô' => 'o',
        'ú' | 'ù' | 'ü' | 'û' => 'u',
        'ñ' => 'n',
        'ç' => 'c',
        c => c,
    }
}

impl Art {
    pub(crate) fn text_w(&self, s: &str) -> i32 {
        s.chars()
            .map(|ch| match fold(ch) {
                ' ' => 5,
                '.' | ':' | ',' | ';' | '|' => 4,
                '-' | '_' | '/' => 6,
                '(' | ')' => 5,
                c => self.glyphs.get(&c).map_or(0, |g| g.w as i32 + 1),
            })
            .sum()
    }

    /// Escribe `s` en tinta con las letras de la pantalla de carga; la base de las letras, en `y` + 10.
    pub(crate) fn text(&self, c: &mut [u32], s: &str, x: i32, y: i32) {
        self.text_in(c, s, x, y, INK);
    }

    pub(crate) fn text_in(&self, c: &mut [u32], s: &str, mut x: i32, y: i32, color: u32) {
        for ch in s.chars() {
            match fold(ch) {
                ' ' => x += 5,
                ',' => {
                    fill(c, x + 1, y + 8, 2, 3, color);
                    x += 4;
                }
                ';' => {
                    fill(c, x + 1, y + 3, 2, 2, color);
                    fill(c, x + 1, y + 8, 2, 3, color);
                    x += 4;
                }
                '|' => {
                    fill(c, x + 1, y - 1, 2, 12, color);
                    x += 4;
                }
                '-' => {
                    fill(c, x, y + 5, 5, 2, color);
                    x += 6;
                }
                '_' => {
                    fill(c, x, y + 9, 5, 2, color);
                    x += 6;
                }
                '/' => {
                    for k in 0..10 {
                        fill(c, x + 4 - k / 2, y + k, 2, 1, color);
                    }
                    x += 6;
                }
                '(' | ')' => {
                    // Un arco de trazos de 2 píxeles, como las letras.
                    for (dx, dy, h) in [(2, -1, 2), (1, 1, 2), (0, 3, 4), (1, 7, 2), (2, 9, 2)] {
                        let dx = if ch == '(' { dx } else { 2 - dx };
                        fill(c, x + dx, y + dy, 2, h, color);
                    }
                    x += 5;
                }
                '.' => {
                    fill(c, x + 1, y + 8, 2, 2, color);
                    x += 4;
                }
                ':' => {
                    fill(c, x + 1, y + 3, 2, 2, color);
                    fill(c, x + 1, y + 8, 2, 2, color);
                    x += 4;
                }
                f => {
                    if let Some(g) = self.glyphs.get(&f) {
                        // Las cifras son más altas (12) que las letras (10): se alinean por abajo.
                        let g = Image { w: g.w, h: g.h, px: g.px.iter().map(|&p| p & 0xFF00_0000 | color).collect() };
                        blit(c, &g, x, y + 10 - g.h as i32);
                        // La tilde de la ñ y las de las vocales, encima.
                        let w = g.w as i32;
                        if f != ch.to_lowercase().next().unwrap_or(ch) {
                            if f == 'n' {
                                fill(c, x + 1, y - 3, w - 2, 1, color);
                            } else if "áéíóúÁÉÍÓÚ".contains(ch) {
                                fill(c, x + w / 2, y - 3, 2, 1, color);
                                fill(c, x + w / 2 + 1, y - 4, 2, 1, color);
                            }
                        }
                        x += w + 1;
                    }
                }
            }
        }
    }

    pub(crate) fn text_c(&self, c: &mut [u32], s: &str, cx: i32, y: i32) {
        self.text(c, s, cx - self.text_w(s) / 2, y);
    }

    pub(crate) fn text_c_in(&self, c: &mut [u32], s: &str, cx: i32, y: i32, color: u32) {
        self.text_in(c, s, cx - self.text_w(s) / 2, y, color);
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Field {
    Uniform,
    Weapons,
}

const FIELDS: &[Field] = &[Field::Uniform, Field::Weapons];

/// Centro del marco de cada jugador.
const CX: [i32; 2] = [187, 375];

fn field_rect(p: usize, f: Field) -> (i32, i32, i32, i32) {
    match f {
        Field::Uniform => (CX[p] - 47, 56, 94, 94),
        Field::Weapons => (CX[p] - 45, 176, 90, 38),
    }
}

/// Cada mapa en la votación.
const CARD_W: i32 = 108;
const CARD_H: i32 = 55;
/// En la votación, el cursor en el límite (los mapas son 0 a 6).
const PICK_LIMIT: usize = 7;
const LIMIT_POS: (i32, i32) = (138, 196);

/// Sitio de cada mapa: cuatro arriba y tres debajo, entre los de arriba.
fn card_rect(i: usize) -> (i32, i32, i32, i32) {
    let (x, y) = if i < 4 { (22 + i as i32 * (CARD_W + 12), 54) } else { (82 + (i as i32 - 4) * (CARD_W + 12), 126) };
    (x, y, CARD_W, CARD_H)
}

fn grow((x, y, w, h): (i32, i32, i32, i32), d: i32) -> (i32, i32, i32, i32) {
    (x - d, y - d, w + 2 * d, h + 2 * d)
}

struct Lobby {
    m: Match,
    ready: [bool; 2],
    /// Ya hay jugador en ese sitio (en red, el otro se ve cuando llega su primer mensaje).
    present: [bool; 2],
    /// Campo de cada jugador en el tablón de uniformes.
    cursor: [usize; 2],
    prev: [u16; 2],
    /// En la votación de mapa (si no, en el tablón de uniformes).
    vote: bool,
    /// Mapa (o el límite, PICK_LIMIT) en el que está cada jugador en la votación.
    pick: [usize; 2],
    /// Ya ha votado (el mapa de `pick`).
    voted: [bool; 2],
}

static mut LOBBY: Option<(Art, Lobby)> = None;
/// La VRAM del juego mientras se enseña la sala.
static mut SAVED_VRAM: Option<Vec<u16>> = None;

/// Los gráficos de la sala (se cargan del disco la primera vez).
pub(crate) fn art() -> &'static Art {
    &lobby().0
}

fn lobby() -> &'static mut (Art, Lobby) {
    unsafe {
        (*std::ptr::addr_of_mut!(LOBBY)).get_or_insert_with(|| {
            let m = Match { stage: 0, limit: 1, chars: [1, 5], weapons: [0, 0] };
            let l = Lobby {
                m,
                ready: [false; 2],
                present: [true, false],
                cursor: [0; 2],
                prev: [0xFFFF; 2],
                vote: false,
                pick: [0; 2],
                voted: [false; 2],
            };
            (Art::load(), l)
        })
    }
}

fn dir(b: u16) -> i32 {
    if b & btn::RIGHT != 0 {
        1
    } else if b & btn::LEFT != 0 {
        -1
    } else {
        0
    }
}

impl Lobby {
    /// Lo que pulsa el jugador `p` en el tablón de uniformes (ya solo lo nuevo): true si ha cambiado algo suyo.
    fn press_pick(&mut self, p: usize, b: u16, can_ready: bool) -> bool {
        let n = FIELDS.len();
        let mut mine = false;
        if b & btn::DOWN != 0 {
            self.cursor[p] = (self.cursor[p] + 1) % n;
            sfx::play(sfx::MOVE);
        }
        if b & btn::UP != 0 {
            self.cursor[p] = (self.cursor[p] + n - 1) % n;
            sfx::play(sfx::MOVE);
        }
        let d = dir(b);
        if d != 0 {
            let step = |v: u8, n: u8| ((v as i32 + d).rem_euclid(n as i32)) as u8;
            match FIELDS[self.cursor[p] % n] {
                Field::Uniform => {
                    // Cada uno con su uniforme: se salta el del otro.
                    let mut c = step(self.m.chars[p], CHARS);
                    if self.present[1 - p] && c == self.m.chars[1 - p] {
                        c = ((c as i32 + d).rem_euclid(CHARS as i32)) as u8;
                    }
                    self.m.chars[p] = c;
                }
                Field::Weapons => self.m.weapons[p] = step(self.m.weapons[p], WEAPON_SETS),
            }
            self.ready[p] = false;
            sfx::play(sfx::MOVE);
            mine = true;
        }
        if b & (btn::CROSS | btn::START) != 0 {
            if can_ready {
                self.ready[p] = !self.ready[p];
                sfx::play(if self.ready[p] { sfx::ACCEPT } else { sfx::BACK });
                mine = true;
            } else {
                // Aún no hay con quién jugar.
                sfx::play(sfx::DENIED);
            }
        }
        mine
    }

    /// Lo que pulsa el jugador `p` en la votación (`host`: también elige el límite). Devuelve si ha cambiado su cursor
    /// o su voto y si ha cambiado el límite.
    fn press_vote(&mut self, p: usize, b: u16, host: bool) -> (bool, bool) {
        if self.voted[p] {
            if b & (btn::CIRCLE | btn::TRIANGLE | btn::CROSS) != 0 {
                self.voted[p] = false;
                sfx::play(sfx::BACK);
                return (true, false);
            }
            return (false, false);
        }
        let old = self.pick[p];
        let k = self.pick[p];
        if k == PICK_LIMIT {
            if b & btn::UP != 0 {
                self.pick[p] = 5;
            }
            let d = dir(b);
            if d != 0 {
                self.m.limit = ((self.m.limit as i32 + d).rem_euclid(LIMITS as i32)) as u8;
                sfx::play(sfx::MOVE);
                return (false, true);
            }
        } else {
            let d = dir(b);
            if d != 0 {
                self.pick[p] = ((k as i32 + d).rem_euclid(STAGES as i32)) as usize;
            }
            if b & btn::DOWN != 0 {
                self.pick[p] = if k < 4 {
                    (k + 4).min(6)
                } else if host {
                    PICK_LIMIT
                } else {
                    k
                };
            }
            if b & btn::UP != 0 && k >= 4 {
                self.pick[p] = k - 4;
            }
            if b & (btn::CROSS | btn::START) != 0 {
                self.voted[p] = true;
                sfx::play(sfx::ACCEPT);
                return (true, false);
            }
        }
        if self.pick[p] != old {
            sfx::play(sfx::MOVE);
        }
        (self.pick[p] != old, false)
    }

    fn enter_vote(&mut self) {
        sfx::play(sfx::ACCEPT);
        self.vote = true;
        self.voted = [false; 2];
        self.pick = [self.m.stage as usize; 2];
    }

    fn draw_pick(&self, art: &Art, ips: Option<&[String; 2]>, local: [bool; 2]) -> Vec<u32> {
        let mut c = art.bg.px.clone();
        for p in 0..2 {
            let cx = CX[p];
            if !self.present[p] {
                art.text_c(&mut c, "esperando", cx, 98);
                art.text_c(&mut c, "jugador 2", cx, 112);
                continue;
            }
            if let Some(Some(img)) = art.portraits.get(self.m.chars[p] as usize) {
                blit(&mut c, img, cx - 46, 57);
            }
            blit(&mut c, &art.weapons[self.m.weapons[p] as usize], cx - 44, 176);
            if let Some(ip) = ips.map(|i| &i[p]) {
                art.text_c(&mut c, ip, cx, 163);
            }
            if self.ready[p] {
                blit(&mut c, &art.done, cx + 47 - art.done.w as i32, 136);
            }
        }
        // Los cursores: el de cada jugador de este PC, grueso; el del otro, fino.
        for p in 0..2 {
            if !self.present[p] || self.ready[p] {
                continue;
            }
            let f = FIELDS[self.cursor[p] % FIELDS.len()];
            frame(&mut c, field_rect(p, f), if local[p] { 2 } else { 1 }, CURSOR[p]);
        }
        c
    }

    /// La votación; con `chosen`, el mapa que se juega (los demás, apagados) y `note` debajo.
    fn draw_vote(&self, art: &Art, local: [bool; 2], chosen: Option<usize>, note: &str) -> Vec<u32> {
        let mut c = art.vote_bg.px.clone();
        art.text_c_in(&mut c, "escenario", 256, 28, LIGHT);
        for i in 0..STAGES as usize {
            let r = card_rect(i);
            frame(&mut c, r, 1, INK);
            blit(&mut c, &art.stages[i], r.0, r.1);
            if chosen.is_some_and(|k| k != i) {
                for y in r.1..r.1 + r.3 {
                    for x in r.0..r.0 + r.2 {
                        let d = &mut c[(y * W as i32 + x) as usize];
                        *d = 0xFF00_0000 | (*d >> 2 & 0x3F3F3F);
                    }
                }
            }
        }
        blit(&mut c, &art.limits[self.m.limit as usize], LIMIT_POS.0, LIMIT_POS.1);
        for p in 0..2 {
            let k = self.pick[p];
            if k == PICK_LIMIT {
                if chosen.is_none() {
                    let (w, h) = (art.limits[0].w as i32, art.limits[0].h as i32);
                    frame(&mut c, (LIMIT_POS.0 - 1, LIMIT_POS.1 - 1, w + 2, h + 2), 2, CURSOR[p]);
                }
                continue;
            }
            let r = card_rect(k);
            if chosen.is_none() || self.voted[p] {
                let t = if self.voted[p] {
                    3
                } else if local[p] {
                    2
                } else {
                    1
                };
                frame(&mut c, grow(r, 2 + 4 * p as i32), t, CURSOR[p]);
            }
            // El voto: una etiqueta con el número del jugador en una esquina del mapa.
            if self.voted[p] {
                let x = if p == 0 { r.0 + 2 } else { r.0 + r.2 - 24 };
                fill(&mut c, x, r.1 + 2, 22, 14, CURSOR[p]);
                art.text_c(&mut c, if p == 0 { "j1" } else { "j2" }, x + 11, r.1 + 3);
            }
        }
        let help = if chosen.is_some() { note } else { "x: votar     circulo: quitar el voto" };
        art.text_c_in(&mut c, help, 256, 221, LIGHT);
        c
    }
}

/// La sala está en pantalla (el vigilante de crash.rs no toma por un cuelgue que el juego no pida retrazados).
static OPEN: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

pub fn open() -> bool {
    OPEN.load(std::sync::atomic::Ordering::Relaxed)
}

/// Pasa la sala a la VRAM (guardando antes la del juego), la enseña y devuelve los botones de este PC.
fn show(c: &[u32]) -> u32 {
    to_screen(c);
    let b = crate::video::present_screen((0, 0, W as i32, H as i32));
    if std::env::var_os("MOH_FAST").is_none() {
        std::thread::sleep(Duration::from_millis(16));
    }
    b
}

/// Para el menú (menu.rs): como `show`, con lo escrito en el teclado.
pub(crate) fn show_menu(c: &[u32]) -> crate::video::MenuInput {
    to_screen(c);
    let i = crate::video::menu_frame((0, 0, W as i32, H as i32));
    if std::env::var_os("MOH_FAST").is_none() {
        std::thread::sleep(Duration::from_millis(16));
    }
    i
}

/// Pasa `c` a la VRAM (guardando antes la del juego).
fn to_screen(c: &[u32]) {
    OPEN.store(true, std::sync::atomic::Ordering::Relaxed);
    unsafe {
        let vram = &mut *std::ptr::addr_of_mut!(crate::video::VRAM);
        let saved = &mut *std::ptr::addr_of_mut!(SAVED_VRAM);
        if saved.is_none() {
            *saved = Some(vram.to_vec());
        }
        for y in 0..H {
            for x in 0..W {
                let p = c[y * W + x];
                let v = ((p >> 19 & 31) | (p >> 11 & 31) << 5 | (p >> 3 & 31) << 10) as u16;
                vram[y * crate::video::VRAM_W + x] = if v == 0 { 0x8000 } else { v };
            }
        }
    }
    crate::gfx::mark_rows(0, H as i32 - 1);
    crate::gfx::upload(0, 0, W as i32, H as i32);
    sfx::pump();
}

/// Devuelve al juego su VRAM.
pub(crate) fn restore_vram() {
    sfx::stop();
    OPEN.store(false, std::sync::atomic::Ordering::Relaxed);
    unsafe {
        if let Some(v) = (*std::ptr::addr_of_mut!(SAVED_VRAM)).take() {
            (*std::ptr::addr_of_mut!(crate::video::VRAM)).copy_from_slice(&v);
            crate::gfx::mark_rows(0, crate::video::VRAM_H as i32 - 1);
            crate::gfx::upload(0, 0, crate::video::VRAM_W as i32, crate::video::VRAM_H as i32);
        }
    }
}

/// Un fotograma de la sala mientras el anfitrión espera a que alguien se una (net.rs): ya puede elegir lo suyo.
pub fn waiting_frame(me: &str) {
    let (art, l) = lobby();
    l.present = [true, false];
    l.vote = false;
    let ips = [me.to_string(), String::new()];
    let c = l.draw_pick(art, Some(&ips), [true, false]);
    let b = show(&c) as u16;
    let new = b & !l.prev[0];
    l.prev[0] = b;
    l.press_pick(0, new, false);
}

/// Se ha unido alguien: la sala se quita hasta que el juego pida la partida.
pub fn waiting_end() {
    restore_vram();
}

/// Elección de un jugador en el tablón de uniformes: jugador, personaje, armas, listo.
const MSG_PLAYER: u8 = b'P';
/// Del anfitrión: se pasa a la votación.
const MSG_VOTE: u8 = b'V';
/// Un jugador en la votación: jugador, mapa (o PICK_LIMIT), votado.
const MSG_PICK: u8 = b'M';
/// Del anfitrión: escenario (sin uso desde la votación) y límite.
const MSG_HOST: u8 = b'H';
/// Del anfitrión: la partida (Match::to_bytes).
const MSG_GO: u8 = b'G';

/// La sala, hasta que se decide el mapa: la partida que se juega.
fn run() -> Match {
    let t0 = Instant::now();
    let net = crate::net::active();
    let me = crate::net::local_player();
    let ips = crate::net::ips();
    let (art, l) = lobby();
    // Este PC ya está; el otro, cuando llegue su primer mensaje (sin red, los dos están aquí).
    l.ready = [false; 2];
    l.present = [true; 2];
    if net {
        l.present[1 - me] = false;
    }
    l.prev = [0xFFFF; 2];
    l.vote = false;
    l.voted = [false; 2];
    let local = if net { [me == 0, me == 1] } else { [true, true] };
    let say_player = |l: &Lobby| {
        crate::net::lobby_send(&[MSG_PLAYER, me as u8, l.m.chars[me], l.m.weapons[me], l.ready[me] as u8]);
    };
    let say_pick = |l: &Lobby| crate::net::lobby_send(&[MSG_PICK, me as u8, l.pick[me] as u8, l.voted[me] as u8]);
    let say_host = |l: &Lobby| crate::net::lobby_send(&[MSG_HOST, l.m.stage, l.m.limit]);
    if net {
        say_player(l);
        if me == 0 {
            say_host(l);
        }
    }
    crate::log!("sala: abierta");
    let m = 'lobby: loop {
        let c = if l.vote { l.draw_vote(art, local, None, "") } else { l.draw_pick(art, ips.as_ref(), local) };
        let b = show(&c);
        if net {
            for msg in crate::net::lobby_recv() {
                let Some((&kind, rest)) = msg.split_first() else {
                    continue;
                };
                match (kind, rest) {
                    (MSG_PLAYER, [p, ch, w, r]) if *p as usize == 1 - me => {
                        let p = *p as usize;
                        l.present[p] = true;
                        l.m.chars[p] = *ch % CHARS;
                        l.m.weapons[p] = *w % WEAPON_SETS;
                        l.ready[p] = *r != 0;
                    }
                    (MSG_VOTE, []) if me == 1 => {
                        l.ready = [true; 2];
                        l.enter_vote();
                        say_pick(l);
                    }
                    (MSG_PICK, [p, k, v]) if *p as usize == 1 - me => {
                        let p = *p as usize;
                        l.present[p] = true;
                        l.pick[p] = (*k as usize).min(PICK_LIMIT);
                        l.voted[p] = *v != 0 && l.pick[p] != PICK_LIMIT;
                    }
                    (MSG_HOST, [_, li]) if me == 1 => l.m.limit = *li % LIMITS,
                    (MSG_GO, rest) if me == 1 => {
                        if let Some(m) = Match::from_bytes(rest) {
                            break 'lobby m;
                        }
                    }
                    _ => crate::log!("sala: mensaje que no entiendo: {msg:?}"),
                }
            }
        }
        let pads: Vec<(usize, u16)> =
            if net { vec![(me, b as u16)] } else { vec![(0, b as u16), (1, (b >> 16) as u16)] };
        for (p, b) in pads {
            let new = b & !l.prev[p];
            l.prev[p] = b;
            if !l.vote {
                if l.press_pick(p, new, l.present[1 - p]) && net {
                    say_player(l);
                }
            } else {
                let (mine, limit) = l.press_vote(p, new, p == 0);
                if net && mine {
                    say_pick(l);
                }
                if net && limit {
                    say_host(l);
                }
            }
        }
        // El anfitrión (o el PC, sin red) lleva la sala: con los dos listos, a votar; con los dos votos, el mapa.
        if !net || me == 0 {
            if !l.vote && l.ready == [true, true] {
                if net {
                    crate::net::lobby_send(&[MSG_VOTE]);
                }
                l.enter_vote();
                if net {
                    say_pick(l);
                }
            } else if l.vote && l.voted == [true, true] {
                l.m.stage = if l.pick[0] == l.pick[1] || t0.elapsed().subsec_nanos() & 1 == 0 {
                    l.pick[0] as u8
                } else {
                    l.pick[1] as u8
                };
                if net {
                    let mut g = vec![MSG_GO];
                    g.extend_from_slice(&l.m.to_bytes());
                    crate::net::lobby_send(&g);
                }
                break l.m;
            }
        }
    };
    // El mapa que sale, un momento.
    l.m = m;
    sfx::play(sfx::ACCEPT);
    let note = if l.voted == [true, true] && l.pick[0] != l.pick[1] { "a suertes entre los dos votos" } else { "" };
    for _ in 0..90 {
        let c = l.draw_vote(art, local, Some(m.stage as usize), note);
        show(&c);
    }
    l.ready = [false; 2];
    l.vote = false;
    restore_vram();
    crate::net::lobby_done(t0.elapsed());
    crate::log!("sala: a jugar ({:.1} s en la sala)", t0.elapsed().as_secs_f64());
    m
}
