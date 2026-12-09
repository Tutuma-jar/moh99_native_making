//! El menú del motor, al arrancar el juego (antes que el juego mismo): jugar la campaña (el juego original, con sus
//! menús; también la pantalla partida en un PC) o jugar en red, como un juego de hoy, sin el lanzador:
//!
//! - La lista de partidas: las de la red local y las VPN (lan.rs contesta a la búsqueda de `proto::lan_search`), cada
//!   una con la red por la que llega, y las salas públicas del servidor de partidas, si hay uno puesto.
//! - Crear partida: directa (los demás la ven en su lista o escriben la dirección de este PC, que se enseña con la red
//!   de la que sale) o en el servidor (con su código; pública o privada).
//! - Unirse con un código (una sala del servidor) o con una dirección (ip o ip:puerto).
//!
//! Sale con `MOH_MENU=1` o al abrir moh.exe sin nada que diga otra cosa (sin `TEST_VARS`); `MOH_MENU=0` lo quita. Lo
//! elegido se guarda en `red.ini`, junto a moh.exe. Si en la partida el otro se va, el juego vuelve a abrirse en el menú
//! (`back_to_menu`), con `MOH_MENU_MSG` diciendo por qué.
//!
//! Teclas: flechas, Intro (aceptar), Escape (atrás), como en los menús del juego; en los campos de texto se escribe sin
//! más. Con mando: cruceta, ✕ y △ (o ○). Para probarlo sin manos, `MOH_INPUT` (botones) y `MOH_TYPE` (texto, video.rs).

use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{mpsc, Arc, Mutex, OnceLock};
use std::time::{Duration, Instant};

use crate::lobby::{self, Art, CURSOR, LIGHT};
use crate::net::Joined;
use crate::psx::pad::btn;
use crate::sfx;
use moh_relay::netif::{self, Iface};
use moh_relay::proto::{self, LanGame, RoomInfo};

/// Lo elegido.
const SEL: u32 = CURSOR[0];
/// Lo secundario.
const DIM: u32 = 0xB8A988;
/// Los errores.
const BAD: u32 = 0xF08060;
/// Las columnas de la lista de partidas: dónde y por qué red.
const COL: [i32; 2] = [205, 350];
const DEFAULT_PORT: u16 = 7777;

/// Variables con las que moh.exe se usa para otra cosa (pruebas, el lanzador en red): sin MOH_MENU, no hay menú.
const TEST_VARS: &[&str] = &[
    "MOH_HOST",
    "MOH_JOIN",
    "MOH_REPLAY",
    "MOH_RECORD",
    "MOH_INPUT",
    "MOH_LEVEL",
    "MOH_MATCH",
    "MOH_EXIT",
    "MOH_HASH",
    "MOH_DUMP",
    "MOH_SCREENSHOT",
    "MOH_DEBUG",
    "MOH_AUTOWIN",
];

/// Se ha entrado al juego desde el menú (para volver a él).
static USED: AtomicBool = AtomicBool::new(false);
/// Las variables MOH_ de cuando se abrió el menú (para volver a abrirlo igual).
static ORIG_ENV: OnceLock<Vec<(String, String)>> = OnceLock::new();

/// Si hay que enseñar el menú al arrancar.
pub fn wanted() -> bool {
    match std::env::var("MOH_MENU") {
        Ok(v) => !v.is_empty() && v != "0",
        Err(_) => !TEST_VARS.iter().any(|k| std::env::var_os(k).is_some()),
    }
}

/// La partida en red se ha acabado (`msg`, por qué): si se entró desde el menú, se vuelve a abrir el juego en él.
pub fn back_to_menu(msg: &str) {
    if !USED.load(Ordering::Relaxed) {
        return;
    }
    let Ok(exe) = std::env::current_exe() else { return };
    let mut cmd = std::process::Command::new(exe);
    for (k, _) in std::env::vars() {
        if k.starts_with("MOH_") {
            cmd.env_remove(k);
        }
    }
    for (k, v) in ORIG_ENV.get().into_iter().flatten() {
        // Lo que se pulsaba y escribía en la prueba no se repite, ni se graba otra vez encima.
        if !["MOH_INPUT", "MOH_TYPE", "MOH_RECORD", "MOH_REPLAY", "MOH_SCREENSHOT"].contains(&k.as_str()) {
            cmd.env(k, v);
        }
    }
    cmd.env("MOH_MENU", "1").env("MOH_MENU_MSG", msg);
    match cmd.spawn() {
        Ok(_) => crate::log!("menú: se vuelve a abrir el juego en el menú"),
        Err(e) => crate::log!("menú: no puedo volver a abrir el juego: {e}"),
    }
}

// --- Lo guardado.

#[derive(Clone, PartialEq)]
struct Prefs {
    /// El servidor de partidas (ip:puerto), o nada.
    server: String,
    /// El nombre de la partida que se crea.
    name: String,
    port: u16,
    /// Crear la partida en el servidor (si no, directa).
    via_server: bool,
    private: bool,
    rollback: bool,
}

fn ini_path() -> PathBuf {
    std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.join("red.ini"))).unwrap_or_else(|| "red.ini".into())
}

impl Prefs {
    fn load() -> Prefs {
        let mut p = Prefs {
            server: String::new(),
            name: format!("Partida de {}", std::env::var("COMPUTERNAME").unwrap_or_else(|_| "alguien".into())),
            port: DEFAULT_PORT,
            via_server: false,
            private: false,
            rollback: false,
        };
        let text = std::fs::read_to_string(ini_path()).unwrap_or_default();
        for line in text.lines() {
            let Some((k, v)) = line.split_once('=') else { continue };
            let (k, v) = (k.trim(), v.trim());
            match k {
                "servidor" => p.server = v.to_string(),
                "nombre" if !v.is_empty() => p.name = v.to_string(),
                "puerto" => p.port = v.parse().unwrap_or(DEFAULT_PORT),
                "por_servidor" => p.via_server = v == "1",
                "privada" => p.private = v == "1",
                "rollback" => p.rollback = v == "1",
                _ => {}
            }
        }
        p
    }

    fn save(&self) {
        let b = |v: bool| if v { "1" } else { "0" };
        let text = format!(
            "# Jugar en red desde el menú del juego (moh.exe lo escribe solo)\nservidor={}\nnombre={}\npuerto={}\n\
             por_servidor={}\nprivada={}\nrollback={}\n",
            self.server,
            self.name,
            self.port,
            b(self.via_server),
            b(self.private),
            b(self.rollback)
        );
        let _ = std::fs::write(ini_path(), text);
    }
}

// --- La búsqueda de partidas, en otro hilo.

#[derive(Default)]
struct Found {
    /// Se busca (el menú está en la lista de partidas) y en qué servidor.
    want: bool,
    server: String,
    ifaces: Vec<Iface>,
    lan: Vec<LanGame>,
    rooms: Option<Result<Vec<RoomInfo>, String>>,
    /// Ya se ha buscado una vez (con este servidor).
    done: bool,
    done_server: String,
}

fn searcher(found: Arc<Mutex<Found>>) {
    loop {
        let (want, server) = {
            let f = found.lock().unwrap();
            (f.want, f.server.clone())
        };
        if !want {
            std::thread::sleep(Duration::from_millis(100));
            continue;
        }
        let ifaces = netif::list();
        let nets: Vec<std::net::Ipv4Addr> = netif::reachable(&ifaces).map(Iface::broadcast).collect();
        let lan = proto::lan_search(&nets, Duration::from_millis(600));
        let rooms = (!server.is_empty()).then(|| proto::fetch_list(&server, Duration::from_secs(2)).map(|r| r.1));
        {
            let mut f = found.lock().unwrap();
            f.ifaces = ifaces;
            f.lan = lan;
            f.rooms = rooms;
            f.done = true;
            f.done_server = server.clone();
        }
        // Otra vez en un segundo y medio, o antes si cambia el servidor.
        let t0 = Instant::now();
        while t0.elapsed() < Duration::from_millis(1500) && found.lock().unwrap().server == server {
            std::thread::sleep(Duration::from_millis(50));
        }
    }
}

// --- Las pantallas.

#[derive(Clone, Copy, PartialEq)]
enum Act {
    Campaign,
    NetMenu,
    Quit,
    Join(usize),
    OpenCreate,
    OpenJoin,
    Back,
    Create,
    JoinTyped,
    Cancel,
}

#[derive(Clone, Copy, PartialEq)]
enum Field {
    Server,
    Name,
    Code,
}

#[derive(Clone, Copy, PartialEq)]
enum Tog {
    ViaServer,
    Private,
    Rollback,
}

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    Button(Act),
    Text(Field),
    Toggle(Tog),
}

/// Una fila que se puede elegir: dónde va, qué pone (en columnas) y qué es.
struct Row {
    y: i32,
    cols: Vec<(i32, String)>,
    kind: Kind,
}

impl Row {
    fn new(y: i32, text: impl Into<String>, kind: Kind) -> Row {
        Row { y, cols: vec![(0, text.into())], kind }
    }
}

enum HostMsg {
    Code(String),
    Done(Result<Joined, String>),
}

enum Screen {
    Start,
    Net,
    Create,
    Join,
    /// Esperando a que alguien se una: `code`, la sala en el servidor (directa, None).
    Hosting { stop: Arc<AtomicBool>, rx: mpsc::Receiver<HostMsg>, code: Option<String>, server: Option<String> },
    /// Uniéndose a `what`.
    Joining { rx: mpsc::Receiver<Result<Joined, String>>, what: String },
}

/// Una partida de la lista.
enum Entry {
    Lan(LanGame, String),
    Room(RoomInfo),
}

struct Menu {
    screen: Screen,
    cur: usize,
    /// Lo que está elegido: si cambian las filas (llega una partida a la lista), el cursor se queda en ello.
    cur_kind: Option<Kind>,
    prefs: Prefs,
    /// Lo que se dice abajo (y si es un error).
    msg: Option<(String, bool)>,
    prev: u16,
    typed_code: String,
    found: Arc<Mutex<Found>>,
    tick: u64,
}

/// Lo que se puede escribir en cada campo.
fn accepts(f: Field, c: char) -> bool {
    match f {
        Field::Server | Field::Code => c.is_ascii_alphanumeric() || ".:-".contains(c),
        Field::Name => c.is_alphanumeric() || " .:,-_()".contains(c),
    }
}

fn max_len(f: Field) -> usize {
    match f {
        Field::Server => 40,
        Field::Code => 40,
        Field::Name => 28,
    }
}

/// El nombre de la red sin su clase («Radmin VPN (VPN)» → «Radmin VPN»): en la lista no cabe más.
fn short(label: &str) -> String {
    label.rsplit_once(" (").map_or(label, |l| l.0).to_string()
}

/// `s` cortado para que quepa en `w` píxeles.
fn fit(art: &Art, s: &str, w: i32) -> String {
    if art.text_w(s) <= w {
        return s.to_string();
    }
    let mut t: String = s.to_string();
    while !t.is_empty() && art.text_w(&format!("{t}..")) > w {
        t.pop();
    }
    format!("{t}..")
}

impl Menu {
    fn entries(&self) -> Vec<Entry> {
        let f = self.found.lock().unwrap();
        let mut v: Vec<Entry> =
            f.lan.iter().map(|g| Entry::Lan(g.clone(), short(&netif::source(&f.ifaces, g.addr.ip())))).collect();
        if f.done_server == self.prefs.server {
            if let Some(Ok(rooms)) = &f.rooms {
                v.extend(rooms.iter().cloned().map(Entry::Room));
            }
        }
        v.truncate(7);
        v
    }

    fn rows(&self) -> Vec<Row> {
        use Kind::*;
        match &self.screen {
            Screen::Start => vec![
                Row::new(80, "campaña: el juego original", Button(Act::Campaign)),
                Row::new(102, "jugar en red", Button(Act::NetMenu)),
                Row::new(124, "salir", Button(Act::Quit)),
            ],
            Screen::Net => {
                let mut rows: Vec<Row> = self
                    .entries()
                    .iter()
                    .enumerate()
                    .map(|(i, e)| {
                        let cols = match e {
                            Entry::Lan(g, via) => vec![(0, g.name.clone()), (COL[0], g.addr.to_string()), (COL[1], via.clone())],
                            Entry::Room(r) => vec![
                                (0, r.name.clone()),
                                (COL[0], format!("{} {}/{}", r.code, r.players, r.max)),
                                (COL[1], "servidor".to_string()),
                            ],
                        };
                        Row { y: 64 + 13 * i as i32, cols, kind: Button(Act::Join(i)) }
                    })
                    .collect();
                rows.push(Row::new(158, "crear partida", Button(Act::OpenCreate)));
                rows.push(Row::new(171, "unirse con código o dirección", Button(Act::OpenJoin)));
                rows.push(Row::new(184, "servidor: ", Text(Field::Server)));
                rows.push(Row::new(197, "volver", Button(Act::Back)));
                rows
            }
            Screen::Create => {
                let p = &self.prefs;
                let yn = |b: bool| if b { "sí" } else { "no" };
                let mut rows = vec![Row::new(60, "nombre: ", Text(Field::Name))];
                rows.push(Row::new(
                    76,
                    if p.via_server && !p.server.is_empty() {
                        "tipo: en el servidor".to_string()
                    } else {
                        format!("tipo: directa, puerto {}", p.port)
                    },
                    Toggle(Tog::ViaServer),
                ));
                if p.via_server && !p.server.is_empty() {
                    rows.push(Row::new(92, format!("privada: {}", yn(p.private)), Toggle(Tog::Private)));
                }
                rows.push(Row::new(108, format!("rollback: {}", yn(p.rollback)), Toggle(Tog::Rollback)));
                rows.push(Row::new(132, "crear", Button(Act::Create)));
                rows.push(Row::new(148, "volver", Button(Act::Back)));
                rows
            }
            Screen::Join => vec![
                Row::new(70, "código o dirección: ", Text(Field::Code)),
                Row::new(94, "unirse", Button(Act::JoinTyped)),
                Row::new(110, "volver", Button(Act::Back)),
            ],
            Screen::Hosting { .. } | Screen::Joining { .. } => vec![Row::new(197, "cancelar", Button(Act::Cancel))],
        }
    }

    fn field(&mut self, f: Field) -> &mut String {
        match f {
            Field::Server => &mut self.prefs.server,
            Field::Name => &mut self.prefs.name,
            Field::Code => &mut self.typed_code,
        }
    }

    fn field_ref(&self, f: Field) -> &str {
        match f {
            Field::Server => &self.prefs.server,
            Field::Name => &self.prefs.name,
            Field::Code => &self.typed_code,
        }
    }

    fn draw(&self, art: &Art, rows: &[Row]) -> Vec<u32> {
        let mut c = art.vote_bg.px.clone();
        let title = match &self.screen {
            Screen::Start => "medal of honor",
            Screen::Net => "jugar en red",
            Screen::Create => "crear partida",
            Screen::Join => "unirse a una partida",
            Screen::Hosting { .. } => "esperando al otro jugador",
            Screen::Joining { .. } => "uniéndose",
        };
        art.text_c_in(&mut c, title, 256, 28, LIGHT);
        let x0 = 28;
        let blink = self.tick / 20 % 2 == 0;
        for (i, r) in rows.iter().enumerate() {
            let on = i == self.cur;
            let color = if on { SEL } else { LIGHT };
            if on {
                lobby::frame(&mut c, (x0 - 6, r.y - 2, 468, 14), 1, SEL);
            }
            let n = r.cols.len();
            for (k, (dx, text)) in r.cols.iter().enumerate() {
                let next = r.cols.get(k + 1).map_or(460, |c| c.0);
                let text = if n > 1 { fit(art, text, next - dx - 8) } else { text.clone() };
                art.text_in(&mut c, &text, x0 + dx, r.y, if k == 0 { color } else { DIM });
            }
            if let Kind::Text(f) = r.kind {
                let x = x0 + art.text_w(&r.cols[0].1);
                let v = self.field_ref(f);
                let shown = if v.is_empty() && !on {
                    match f {
                        Field::Server => "ninguno".to_string(),
                        _ => String::new(),
                    }
                } else {
                    fit(art, v, 460 - x)
                };
                art.text_in(&mut c, &shown, x, r.y, if on { SEL } else { DIM });
                if on && blink {
                    lobby::fill(&mut c, x + art.text_w(&shown) + 1, r.y + 9, 5, 2, SEL);
                }
            }
        }
        // Lo propio de cada pantalla.
        match &self.screen {
            Screen::Start => {
                art.text_c_in(&mut c, "también para dos jugadores en este pc", 256, 150, DIM);
            }
            Screen::Net => {
                art.text_in(&mut c, "partida", x0, 48, DIM);
                art.text_in(&mut c, "dónde", x0 + COL[0], 48, DIM);
                art.text_in(&mut c, "por", x0 + COL[1], 48, DIM);
                let f = self.found.lock().unwrap();
                if rows.len() == 4 {
                    let t = if !f.done {
                        "buscando partidas..."
                    } else {
                        "nadie espera todavía"
                    };
                    art.text_c_in(&mut c, t, 256, 90, LIGHT);
                }
                if let (Some(Err(e)), true) = (&f.rooms, f.done_server == self.prefs.server) {
                    if self.msg.is_none() {
                        art.text_c_in(&mut c, &fit(art, &format!("servidor: {e}"), 470), 256, 140, BAD);
                    }
                }
            }
            Screen::Create => {
                let t = if self.prefs.server.is_empty() {
                    "te ven los de tu red o tu vpn"
                } else {
                    "izquierda o derecha: cambiar"
                };
                art.text_c_in(&mut c, t, 256, 178, DIM);
            }
            Screen::Join => {
                art.text_c_in(&mut c, "código: una sala del servidor", 256, 140, DIM);
                art.text_c_in(&mut c, "o una ip: 192.168.1.20:7777", 256, 154, DIM);
            }
            Screen::Hosting { code, server, .. } => match code {
                Some(code) => {
                    art.text_c_in(&mut c, "el código de la sala:", 256, 64, LIGHT);
                    let spaced: String = code.chars().flat_map(|ch| [ch, ' ']).collect();
                    art.text_c_in(&mut c, spaced.trim_end(), 256, 84, SEL);
                    let s = fit(art, &format!("servidor {}", server.as_deref().unwrap_or("")), 470);
                    art.text_c_in(&mut c, &s, 256, 104, DIM);
                    art.text_c_in(&mut c, "el otro escribe este código", 256, 128, LIGHT);
                    if !self.prefs.private {
                        art.text_c_in(&mut c, "o la elige en su lista", 256, 142, LIGHT);
                    }
                }
                None if server.is_some() => art.text_c_in(&mut c, "creando la sala...", 256, 84, LIGHT),
                None => {
                    art.text_c_in(&mut c, "te ven en su lista los de tu red", 256, 50, LIGHT);
                    art.text_c_in(&mut c, "o tu vpn; si no, que escriban:", 256, 64, LIGHT);
                    let f = self.found.lock().unwrap();
                    for (i, it) in netif::reachable(&f.ifaces).take(6).enumerate() {
                        let y = 86 + 15 * i as i32;
                        art.text_in(&mut c, &format!("{}:{}", it.ip, self.prefs.port), 40, y, SEL);
                        art.text_in(&mut c, &fit(art, &it.label(), 230), 250, y, DIM);
                    }
                }
            },
            Screen::Joining { what, .. } => {
                art.text_c_in(&mut c, &fit(art, &format!("conectando con {what}..."), 470), 256, 90, LIGHT);
            }
        }
        if let Some((m, bad)) = &self.msg {
            art.text_c_in(&mut c, &fit(art, m, 476), 256, 209, if *bad { BAD } else { LIGHT });
        }
        let on_text = rows.get(self.cur).is_some_and(|r| matches!(r.kind, Kind::Text(_)));
        let help = if on_text {
            "escribe   intro: aceptar   esc: atrás"
        } else {
            "intro: aceptar   esc: atrás"
        };
        art.text_c_in(&mut c, help, 256, 223, DIM);
        c
    }

    fn go(&mut self, s: Screen) {
        self.screen = s;
        self.cur = 0;
        self.cur_kind = None;
        let want = matches!(self.screen, Screen::Net | Screen::Hosting { .. });
        self.found.lock().unwrap().want = want;
    }

    fn say(&mut self, m: impl Into<String>, bad: bool) {
        self.msg = Some((m.into(), bad));
    }

    /// Atrás (Escape, ○).
    fn back(&mut self) {
        sfx::play(sfx::BACK);
        self.msg = None;
        match self.screen {
            Screen::Start => {}
            Screen::Net => {
                self.prefs.save();
                self.go(Screen::Start);
            }
            Screen::Create | Screen::Join => {
                self.prefs.save();
                self.go(Screen::Net);
            }
            Screen::Hosting { .. } | Screen::Joining { .. } => {
                self.act(Act::Cancel);
            }
        }
    }

    /// Hace `a`; Some cuando el menú se acaba (con la partida en red, o sin ella para la campaña).
    fn act(&mut self, a: Act) -> Option<Option<(Joined, usize)>> {
        self.msg = None;
        match a {
            Act::Campaign => {
                sfx::play(sfx::ACCEPT);
                return Some(None);
            }
            Act::NetMenu => {
                sfx::play(sfx::ACCEPT);
                self.go(Screen::Net);
            }
            Act::Quit => {
                crate::log!("menú: salir");
                std::process::exit(0);
            }
            Act::Back => self.back(),
            Act::OpenCreate => {
                sfx::play(sfx::ACCEPT);
                self.prefs.save();
                self.go(Screen::Create);
            }
            Act::OpenJoin => {
                sfx::play(sfx::ACCEPT);
                self.prefs.save();
                self.go(Screen::Join);
            }
            Act::Join(i) => {
                let Some(e) = self.entries().into_iter().nth(i) else { return None };
                sfx::play(sfx::ACCEPT);
                match e {
                    Entry::Lan(g, _) => self.join(g.addr.to_string(), None),
                    Entry::Room(r) => self.join(r.code.clone(), Some(self.prefs.server.clone())),
                }
            }
            Act::JoinTyped => {
                let t = self.typed_code.trim().to_string();
                if t.is_empty() {
                    sfx::play(sfx::DENIED);
                    self.say("escribe un código o una dirección", true);
                } else if t.contains('.') || t.contains(':') {
                    sfx::play(sfx::ACCEPT);
                    let addr = if t.contains(':') { t } else { format!("{t}:{DEFAULT_PORT}") };
                    self.join(addr, None);
                } else if self.prefs.server.is_empty() {
                    sfx::play(sfx::DENIED);
                    self.say("falta el servidor de partidas", true);
                } else {
                    sfx::play(sfx::ACCEPT);
                    self.join(t.to_ascii_uppercase(), Some(self.prefs.server.clone()));
                }
            }
            Act::Create => {
                sfx::play(sfx::ACCEPT);
                self.prefs.save();
                self.create();
            }
            Act::Cancel => {
                sfx::play(sfx::BACK);
                if let Screen::Hosting { stop, .. } = &self.screen {
                    stop.store(true, Ordering::Relaxed);
                }
                let back = if matches!(self.screen, Screen::Hosting { .. }) { Screen::Create } else { Screen::Net };
                crate::log!("menú: cancelado");
                self.go(back);
            }
        }
        None
    }

    fn join(&mut self, target: String, server: Option<String>) {
        let (tx, rx) = mpsc::channel();
        let what = match &server {
            Some(s) => format!("la sala {target} de {s}"),
            None => target.clone(),
        };
        crate::log!("menú: unirse a {what}");
        std::thread::spawn(move || {
            let r = match server {
                Some(s) => crate::net::join_room(&s, &target),
                None => crate::net::join_direct(&target),
            };
            let _ = tx.send(r);
        });
        self.go(Screen::Joining { rx, what });
    }

    fn create(&mut self) {
        let p = self.prefs.clone();
        crate::net::host_env(p.rollback);
        std::env::set_var("MOH_ROOM_NAME", &p.name);
        let stop = Arc::new(AtomicBool::new(false));
        let (tx, rx) = mpsc::channel();
        let server = (p.via_server && !p.server.is_empty()).then(|| p.server.clone());
        {
            let stop = stop.clone();
            let server = server.clone();
            std::thread::spawn(move || {
                let r = match server {
                    Some(s) => match crate::net::create_room(&s, &p.name, !p.private) {
                        Ok((link, code)) => {
                            let _ = tx.send(HostMsg::Code(code));
                            crate::net::host_room(link, &stop)
                        }
                        Err(e) => Err(e),
                    },
                    None => crate::net::host_direct(p.port, &stop),
                };
                let _ = tx.send(HostMsg::Done(r));
            });
        }
        crate::log!("menú: partida creada ({})", server.as_deref().map_or("directa".to_string(), |s| format!("en {s}")));
        self.go(Screen::Hosting { stop, rx, code: None, server });
    }

    /// Lo que ha pasado en los saludos en marcha.
    fn poll(&mut self) -> Option<(Joined, usize)> {
        let mut done = None;
        match &mut self.screen {
            Screen::Hosting { rx, code, .. } => {
                while let Ok(m) = rx.try_recv() {
                    match m {
                        HostMsg::Code(c) => *code = Some(c),
                        HostMsg::Done(r) => done = Some((r, 0)),
                    }
                }
            }
            Screen::Joining { rx, .. } => match rx.try_recv() {
                Ok(r) => done = Some((r, 1)),
                Err(mpsc::TryRecvError::Disconnected) => done = Some((Err("el saludo se ha cortado".into()), 1)),
                Err(mpsc::TryRecvError::Empty) => {}
            },
            _ => {}
        }
        match done? {
            (Ok(j), player) => Some((j, player)),
            (Err(e), player) => {
                crate::log!("menú: {e}");
                sfx::play(sfx::DENIED);
                self.go(if player == 0 { Screen::Create } else { Screen::Net });
                self.say(e, true);
                None
            }
        }
    }

    /// Un fotograma: pinta, lee y atiende. Some cuando se acaba el menú.
    fn frame(&mut self, art: &Art) -> Option<Option<(Joined, usize)>> {
        self.tick += 1;
        if let Some(j) = self.poll() {
            return Some(Some(j));
        }
        let rows = self.rows();
        if let Some(i) = self.cur_kind.and_then(|k| rows.iter().position(|r| r.kind == k)) {
            self.cur = i;
        }
        self.cur = self.cur.min(rows.len().saturating_sub(1));
        self.cur_kind = rows.get(self.cur).map(|r| r.kind);
        // El servidor se busca cuando se ha acabado de escribir (no con cada letra).
        if self.cur_kind != Some(Kind::Text(Field::Server)) {
            self.found.lock().unwrap().server = self.prefs.server.trim().to_string();
        }
        let c = self.draw(art, &rows);
        let inp = lobby::show_menu(&c);
        let new = inp.buttons & !self.prev;
        self.prev = inp.buttons;
        let Some(row) = rows.get(self.cur) else { return None };
        let kind = row.kind;
        if inp.esc {
            self.back();
            return None;
        }
        if new & btn::DOWN != 0 && self.cur + 1 < rows.len() {
            self.cur += 1;
            self.cur_kind = Some(rows[self.cur].kind);
            sfx::play(sfx::MOVE);
            return None;
        }
        if new & btn::UP != 0 && self.cur > 0 {
            self.cur -= 1;
            self.cur_kind = Some(rows[self.cur].kind);
            sfx::play(sfx::MOVE);
            return None;
        }
        match kind {
            Kind::Text(f) => {
                // En un campo, las letras son letras (Z y X no son ✕ ni ○): solo Intro acepta.
                let max = max_len(f);
                let s = self.field(f);
                for ch in inp.typed {
                    if accepts(f, ch) && s.chars().count() < max {
                        s.push(ch);
                    }
                }
                if inp.backspace {
                    s.pop();
                }
                if new & btn::START != 0 {
                    match f {
                        Field::Code => return self.act(Act::JoinTyped),
                        Field::Server => {
                            sfx::play(sfx::ACCEPT);
                            self.prefs.server = self.prefs.server.trim().to_string();
                            self.prefs.save();
                            self.say("servidor guardado", false);
                        }
                        Field::Name => {
                            sfx::play(sfx::MOVE);
                            self.cur += 1;
                            self.cur_kind = rows.get(self.cur).map(|r| r.kind);
                        }
                    }
                }
            }
            Kind::Toggle(t) => {
                if new & (btn::LEFT | btn::RIGHT | btn::CROSS | btn::START) != 0 {
                    let p = &mut self.prefs;
                    match t {
                        Tog::ViaServer => {
                            if p.server.is_empty() {
                                sfx::play(sfx::DENIED);
                                self.say("pon antes el servidor de partidas", true);
                                return None;
                            }
                            p.via_server = !p.via_server;
                        }
                        Tog::Private => p.private = !p.private,
                        Tog::Rollback => p.rollback = !p.rollback,
                    }
                    sfx::play(sfx::MOVE);
                } else if new & (btn::CIRCLE | btn::TRIANGLE) != 0 {
                    self.back();
                }
            }
            Kind::Button(a) => {
                if new & (btn::CROSS | btn::START) != 0 {
                    return self.act(a);
                }
                if new & (btn::CIRCLE | btn::TRIANGLE) != 0 {
                    self.back();
                }
            }
        }
        None
    }
}

/// El menú, con la ventana y el sonido ya en marcha y antes de arrancar el juego. Vuelve para jugar la campaña o con
/// la partida en red ya empezada (net::begin).
pub fn run() {
    let t0 = Instant::now();
    let _ = ORIG_ENV.set(std::env::vars().filter(|(k, _)| k.starts_with("MOH_")).collect());
    crate::log!("menú: abierto");
    crate::video::set_menu(true);
    let found: Arc<Mutex<Found>> = Arc::default();
    {
        let found = found.clone();
        std::thread::spawn(move || searcher(found));
    }
    let mut m = Menu {
        screen: Screen::Start,
        cur: 0,
        cur_kind: None,
        prefs: Prefs::load(),
        msg: std::env::var("MOH_MENU_MSG").ok().filter(|v| !v.is_empty()).map(|v| (v, true)),
        prev: 0xFFFF,
        typed_code: String::new(),
        found: found.clone(),
        tick: 0,
    };
    std::env::remove_var("MOH_MENU_MSG");
    let art = lobby::art();
    let out = loop {
        if let Some(o) = m.frame(art) {
            break o;
        }
    };
    found.lock().unwrap().want = false;
    lobby::restore_vram();
    crate::video::set_menu(false);
    crate::clock::forgive(t0.elapsed());
    match out {
        None => {
            // Si se llegó a crear una partida y se canceló, fuera lo que puso para la red (la sala, la vista propia…).
            let orig = ORIG_ENV.get().cloned().unwrap_or_default();
            for k in crate::replay::ENV.iter().chain(&["MOH_ROLLBACK", "MOH_ROOM_NAME"]) {
                match orig.iter().find(|(o, _)| o == k) {
                    Some((_, v)) => std::env::set_var(k, v),
                    None => std::env::remove_var(k),
                }
            }
            crate::log!("menú: la campaña");
        }
        Some((j, player)) => {
            USED.store(true, Ordering::Relaxed);
            crate::log!("menú: en red, jugador {}", player + 1);
            crate::net::begin(j, player);
        }
    }
}
