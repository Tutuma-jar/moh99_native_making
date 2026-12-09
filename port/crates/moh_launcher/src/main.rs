//! El lanzador de la carpeta portátil (tools/portable.ps1): elige cómo jugar y arranca `moh.exe`, que está a su lado,
//! con las variables de entorno de port/README.md. Recuerda lo elegido en `lanzador.ini`, junto a él.
//!
//! - Jugar (`MOH_MENU=1`): el juego abre su menú (port/crates/moh/src/menu.rs): la campaña, uno o dos jugadores en
//!   este PC, o jugar en red con la lista de partidas, crear una o unirse con un código o una dirección.
//! - Lo mismo que el menú, desde aquí (lo de antes del menú; sigue sirviendo para un acceso directo con `--jugar`):
//! - Crear partida en red (`MOH_HOST`, con `MOH_LOBBY=1`): este PC es el jugador 1 y espera en un puerto; el lanzador
//!   enseña su IP. Al unirse el otro, los dos pasan a la sala de espera (port/crates/moh/src/lobby.rs) y cada uno ve su
//!   vista a pantalla completa.
//! - Unirse (`MOH_JOIN`): la IP y el puerto del que ha creado la partida.
//!
//! `--jugar` arranca enseguida con lo guardado (para un acceso directo).
//!
//! Mientras el juego está abierto, el lanzador enseña lo último que `moh.log` dice de la red; al cerrarse el juego, dice
//! por qué.
#![windows_subsystem = "windows"]

use eframe::egui;
use std::path::{Path, PathBuf};
use std::process::{Child, Command};
use std::sync::{Arc, Mutex};
use std::time::Duration;

use moh_relay::netif::{self, Iface};
use moh_relay::proto::{self, LanGame, RoomInfo};

#[derive(Clone, Copy, PartialEq)]
enum Mode {
    Local,
    Host,
    Join,
}

struct Settings {
    mode: Mode,
    host_port: String,
    join_ip: String,
    join_port: String,
    delay: u32,
    /// Por el servidor intermedio (moh_relay): su dirección y, al unirse, el código de la sala.
    relay: bool,
    relay_addr: String,
    room: String,
    /// Al crear por el servidor: el nombre de la sala y si sale en la lista.
    room_name: String,
    room_private: bool,
    /// Rollback en vez de esperar al otro (lo decide el anfitrión).
    rollback: bool,
    mouse: bool,
    sens: f32,
    invert: bool,
    wide: bool,
    console_tex: bool,
    /// Sin fotogramas intermedios (30 por segundo, como en la consola).
    no_interp: bool,
    /// Veces la distancia de dibujo de la consola (MOH_DRAWDIST, lo decide el anfitrión).
    draw_dist: u32,
    /// Texturas de cerca: 0 pixeladas, 1 nítidas, 2 suaves (MOH_TEXFILTER).
    tex_filter: u32,
    /// Niebla y cielo como en la consola (MOH_FOG=0, MOH_SKYSMOOTH=0).
    console_fog: bool,
    /// Sin niebla: se ve hasta donde llega la distancia de dibujo (MOH_NOFOG=1).
    no_fog: bool,
    /// Sin la luz de los fogonazos (MOH_FLASHLIGHT=0).
    no_flash_light: bool,
    scale: u32,
    soft: bool,
    /// Ruta del `.bin`, si no es el que hay en la carpeta.
    disc: String,
}

impl Default for Settings {
    fn default() -> Self {
        Settings {
            mode: Mode::Local,
            host_port: "7777".into(),
            join_ip: String::new(),
            join_port: "7777".into(),
            delay: 0,
            relay: false,
            relay_addr: String::new(),
            room: String::new(),
            room_name: String::new(),
            room_private: false,
            rollback: false,
            mouse: false,
            sens: 1.0,
            invert: false,
            wide: false,
            console_tex: false,
            no_interp: false,
            draw_dist: 4,
            tex_filter: 1,
            console_fog: false,
            no_fog: false,
            no_flash_light: false,
            scale: 0,
            soft: false,
            disc: String::new(),
        }
    }
}

impl Settings {
    fn load(path: &Path) -> Settings {
        let mut s = Settings::default();
        let Ok(text) = std::fs::read_to_string(path) else {
            return s;
        };
        for line in text.lines() {
            let Some((k, v)) = line.split_once('=') else {
                continue;
            };
            let (k, v) = (k.trim(), v.trim());
            let b = v == "1";
            match k {
                "modo" => {
                    s.mode = match v {
                        "crear" => Mode::Host,
                        "unirse" => Mode::Join,
                        _ => Mode::Local,
                    }
                }
                "puerto" => s.host_port = v.into(),
                "ip" => s.join_ip = v.into(),
                "puerto_otro" => s.join_port = v.into(),
                // «retardo» (de antes, siempre fijo) ya no se lee: ahora por defecto es automático.
                "retardo_red" => s.delay = v.parse().unwrap_or(0),
                "servidor" => s.relay = b,
                "servidor_dir" => s.relay_addr = v.into(),
                "sala" => s.room = v.into(),
                "nombre_sala" => s.room_name = v.into(),
                "sala_privada" => s.room_private = b,
                "rollback" => s.rollback = b,
                "raton" => s.mouse = b,
                "sensibilidad" => s.sens = v.parse().unwrap_or(1.0),
                "invertir" => s.invert = b,
                "panoramico" => s.wide = b,
                // Antes "perspectiva" (apagada por defecto); ahora va puesta salvo que se pida lo contrario.
                "texturas_consola" => s.console_tex = b,
                "sin_intermedios" => s.no_interp = b,
                "distancia" => s.draw_dist = v.parse::<u32>().unwrap_or(4).clamp(1, 8),
                "filtro" => s.tex_filter = v.parse::<u32>().unwrap_or(1).min(2),
                "niebla_consola" => s.console_fog = b,
                "sin_niebla" => s.no_fog = b,
                "sin_luz_disparos" => s.no_flash_light = b,
                // Antes "escala" (4 por defecto); ahora 0 es automática (con bordes suavizados).
                "resolucion" => s.scale = v.parse().unwrap_or(0),
                "software" => s.soft = b,
                "disco" => s.disc = v.into(),
                _ => {}
            }
        }
        s
    }

    fn save(&self, path: &Path) {
        let mode = match self.mode {
            Mode::Local => "local",
            Mode::Host => "crear",
            Mode::Join => "unirse",
        };
        let b = |x: bool| if x { "1" } else { "0" };
        let text = format!(
            "modo={mode}\npuerto={}\nip={}\npuerto_otro={}\nretardo_red={}\nservidor={}\nservidor_dir={}\nsala={}\nnombre_sala={}\nsala_privada={}\nrollback={}\nraton={}\nsensibilidad={}\ninvertir={}\n\
             panoramico={}\ntexturas_consola={}\nsin_intermedios={}\ndistancia={}\nfiltro={}\nniebla_consola={}\nsin_niebla={}\nsin_luz_disparos={}\nresolucion={}\nsoftware={}\ndisco={}\n",
            self.host_port,
            self.join_ip,
            self.join_port,
            self.delay,
            b(self.relay),
            self.relay_addr,
            self.room,
            self.room_name,
            b(self.room_private),
            b(self.rollback),
            b(self.mouse),
            self.sens,
            b(self.invert),
            b(self.wide),
            b(self.console_tex),
            b(self.no_interp),
            self.draw_dist,
            self.tex_filter,
            b(self.console_fog),
            b(self.no_fog),
            b(self.no_flash_light),
            self.scale,
            b(self.soft),
            self.disc
        );
        let _ = std::fs::write(path, text);
    }
}

/// La imagen del disco que usará el juego: la elegida o el primer `.bin` de la carpeta (como hace moh.exe).
fn find_disc(dir: &Path, chosen: &str) -> Option<PathBuf> {
    if !chosen.is_empty() {
        let p = PathBuf::from(chosen);
        return p.is_file().then_some(p);
    }
    let mut bins: Vec<PathBuf> = std::fs::read_dir(dir)
        .ok()?
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("bin")))
        .collect();
    bins.sort();
    bins.into_iter().next()
}

struct App {
    dir: PathBuf,
    s: Settings,
    child: Option<Child>,
    /// Lo último que ha dicho moh.log de la red mientras el juego está en marcha, o cómo acabó.
    status: String,
    status_bad: bool,
    /// El código de la sala en el servidor, cuando este PC la ha creado.
    room: Option<String>,
    search: Arc<Mutex<Search>>,
}

/// Qué se busca (lo pone la ventana en cada fotograma) y lo encontrado (lo pone el hilo que busca).
#[derive(Default)]
struct Search {
    want: Option<Want>,
    /// Lo encontrado y para qué búsqueda.
    lan: Vec<LanGame>,
    relay: Option<Result<(String, Vec<RoomInfo>), String>>,
    done_for: Option<Want>,
    /// Las redes de este PC (las pide el hilo al empezar; tarda un segundo).
    ifaces: Option<Vec<Iface>>,
}

#[derive(Clone, PartialEq)]
enum Want {
    Lan,
    Relay(String),
}

/// Busca cada dos segundos lo que pida la ventana.
fn searcher(search: Arc<Mutex<Search>>) {
    let ifaces = netif::list();
    let nets: Vec<std::net::Ipv4Addr> = netif::reachable(&ifaces).map(Iface::broadcast).collect();
    search.lock().unwrap().ifaces = Some(ifaces);
    loop {
        let want = search.lock().unwrap().want.clone();
        match want.clone() {
            None => {
                std::thread::sleep(Duration::from_millis(200));
                continue;
            }
            Some(Want::Lan) => {
                let found = proto::lan_search(&nets, Duration::from_millis(700));
                let mut s = search.lock().unwrap();
                s.lan = found;
                s.done_for = want;
            }
            Some(Want::Relay(addr)) => {
                let r = proto::fetch_list(&addr, Duration::from_secs(3));
                let mut s = search.lock().unwrap();
                s.relay = Some(r);
                s.done_for = want;
            }
        }
        // Hasta dos segundos, o menos si cambia lo que se busca.
        let t0 = std::time::Instant::now();
        while t0.elapsed() < Duration::from_secs(2) && {
            let s = search.lock().unwrap();
            s.want == s.done_for
        } {
            std::thread::sleep(Duration::from_millis(100));
        }
    }
}

impl App {
    fn ini(&self) -> PathBuf {
        self.dir.join("lanzador.ini")
    }

    fn log_path(&self) -> PathBuf {
        self.dir.join("moh.log")
    }

    /// Las líneas de moh.log que hablan de la red (sin el «red: »).
    fn net_lines(&self) -> Vec<String> {
        let Ok(log) = std::fs::read(self.log_path()) else { return Vec::new() };
        String::from_utf8_lossy(&log).lines().filter_map(|l| l.strip_prefix("red: ").map(str::to_string)).collect()
    }

    /// La última línea de moh.log que habla de la red.
    fn last_net_line(&self) -> Option<String> {
        let log = std::fs::read(self.log_path()).ok()?;
        let text = String::from_utf8_lossy(&log);
        text.lines().rev().find_map(|l| l.strip_prefix("red: ").map(str::to_string))
    }

    fn launch(&mut self) {
        self.s.save(&self.ini());
        let exe = self.dir.join("moh.exe");
        if !exe.is_file() {
            self.set_status("No encuentro moh.exe junto al lanzador.", true);
            return;
        }
        let mut cmd = Command::new(&exe);
        cmd.current_dir(&self.dir);
        for (k, _) in std::env::vars() {
            if k.starts_with("MOH_") {
                cmd.env_remove(k);
            }
        }
        let s = &self.s;
        if s.mode != Mode::Local && s.relay {
            if s.relay_addr.trim().is_empty() {
                self.set_status("Pon la dirección del servidor (ip:puerto).", true);
                return;
            }
            cmd.env("MOH_RELAY", s.relay_addr.trim());
        }
        match s.mode {
            Mode::Local => {
                cmd.env("MOH_MENU", "1");
            }
            Mode::Host => {
                // La sala de espera: la partida se elige allí y se vuelve a ella al acabar.
                // Retardo 0: automático (el juego mide la red al empezar).
                // Por el servidor, MOH_HOST solo dice que se crea una sala.
                let host = if s.relay { "1" } else { s.host_port.trim() };
                cmd.env("MOH_HOST", host).env("MOH_NET_DELAY", s.delay.to_string()).env("MOH_LOBBY", "1");
                if s.rollback {
                    cmd.env("MOH_ROLLBACK", "1");
                }
                if s.relay {
                    if !s.room_name.trim().is_empty() {
                        cmd.env("MOH_ROOM_NAME", s.room_name.trim());
                    }
                    if s.room_private {
                        cmd.env("MOH_ROOM_PRIVATE", "1");
                    }
                }
            }
            Mode::Join if s.relay => {
                let code = s.room.trim();
                if code.is_empty() {
                    self.set_status("Pon el código de la sala.", true);
                    return;
                }
                cmd.env("MOH_JOIN", code);
            }
            Mode::Join => {
                let ip = s.join_ip.trim();
                if ip.is_empty() {
                    self.set_status("Pon la IP del que ha creado la partida.", true);
                    return;
                }
                cmd.env("MOH_JOIN", format!("{ip}:{}", s.join_port.trim()));
            }
        }
        if s.mouse {
            cmd.env("MOH_MOUSE", "1").env("MOH_MOUSE_SENS", format!("{}", s.sens));
            if s.invert {
                cmd.env("MOH_MOUSE_INVERT", "1");
            }
        }
        // En red, lo que cambia el juego (el panorámico) lo decide el anfitrión.
        if s.wide && s.mode != Mode::Join {
            cmd.env("MOH_WIDE", "1");
        }
        if s.no_interp {
            cmd.env("MOH_INTERP", "0");
        }
        if s.console_tex {
            cmd.env("MOH_PERSPECTIVE", "0");
        }
        // La distancia y el cielo cambian lo que dibuja el juego: en red, los del anfitrión.
        if s.mode != Mode::Join {
            cmd.env("MOH_DRAWDIST", s.draw_dist.to_string());
            if s.console_fog {
                cmd.env("MOH_SKYSMOOTH", "0");
            }
        }
        cmd.env("MOH_TEXFILTER", s.tex_filter.to_string());
        if s.console_fog {
            cmd.env("MOH_FOG", "0");
        } else if s.no_fog {
            cmd.env("MOH_NOFOG", "1");
        }
        if s.no_flash_light {
            cmd.env("MOH_FLASHLIGHT", "0");
        }
        if s.scale != 0 {
            cmd.env("MOH_SCALE", s.scale.to_string());
        }
        if s.soft {
            cmd.env("MOH_RENDER", "soft");
        }
        if !s.disc.is_empty() {
            cmd.env("MOH_DISC", &s.disc);
        }
        // El código de la sala se lee de moh.log: que no salga el de la vez anterior.
        let _ = std::fs::remove_file(self.log_path());
        self.room = None;
        match cmd.spawn() {
            Ok(c) => {
                self.child = Some(c);
                let msg = match s.mode {
                    Mode::Local => "En marcha.",
                    Mode::Host => "Esperando a que se una el otro jugador…",
                    Mode::Join => "Conectando…",
                };
                self.set_status(msg, false);
            }
            Err(e) => self.set_status(&format!("No puedo arrancar moh.exe: {e}"), true),
        }
    }

    /// Las partidas del servidor; devuelve el código de la que se ha pulsado.
    fn relay_list(&self, ui: &mut egui::Ui) -> Option<String> {
        let s = self.search.lock().unwrap();
        let fresh = s.done_for == s.want;
        let mut pick = None;
        match (&s.relay, fresh) {
            (Some(Ok((server, rooms))), true) => {
                ui.strong(format!("Partidas en «{server}»"));
                if rooms.is_empty() {
                    ui.label("Ninguna esperando ahora. Crea tú una, o espera a que alguien la cree.");
                }
                egui::Grid::new("rooms").num_columns(3).striped(true).show(ui, |ui| {
                    for r in rooms {
                        ui.label(&r.name);
                        ui.label(format!("{}/{}", r.players, r.max));
                        if ui.button("Entrar").clicked() {
                            pick = Some(r.code.clone());
                        }
                        ui.end_row();
                    }
                });
            }
            (Some(Err(e)), true) => {
                ui.colored_label(ui.visuals().error_fg_color, format!("El servidor: {e}"));
            }
            _ if self.s.relay_addr.trim().is_empty() => {
                ui.label("Pon la dirección del servidor para ver sus partidas.");
            }
            _ => {
                ui.label("Preguntando al servidor…");
            }
        }
        ui.add_space(4.0);
        pick
    }

    /// Las partidas de la red local; devuelve la dirección de la que se ha pulsado.
    fn lan_list(&self, ui: &mut egui::Ui) -> Option<std::net::SocketAddr> {
        let s = self.search.lock().unwrap();
        let mut pick = None;
        if s.done_for != Some(Want::Lan) {
            ui.label("Buscando partidas en tu red…");
        } else if s.lan.is_empty() {
            ui.label("En tu red no hay nadie esperando (el otro tiene que darle antes a «Crear partida en red»).");
        } else {
            ui.strong("Partidas en tu red");
            egui::Grid::new("lan").num_columns(3).striped(true).show(ui, |ui| {
                for g in &s.lan {
                    ui.label(&g.name);
                    ui.monospace(g.addr.to_string()).on_hover_text(match &s.ifaces {
                        Some(i) => format!("Por {}", netif::source(i, g.addr.ip())),
                        None => String::new(),
                    });
                    if ui.button("Entrar").clicked() {
                        pick = Some(g.addr);
                    }
                    ui.end_row();
                }
            });
        }
        ui.add_space(4.0);
        pick
    }

    fn set_status(&mut self, msg: &str, bad: bool) {
        self.status = msg.to_string();
        self.status_bad = bad;
    }

    /// Mira si el juego sigue en marcha y qué dice de la red.
    fn poll(&mut self) {
        let Some(child) = self.child.as_mut() else {
            return;
        };
        match child.try_wait() {
            Ok(None) => {
                if self.s.mode != Mode::Local {
                    if self.room.is_none() && self.s.mode == Mode::Host && self.s.relay {
                        self.room = self.net_lines().iter().find_map(|l| room_code(l).map(str::to_string));
                    }
                    if let Some(l) = self.last_net_line() {
                        self.status = l;
                        self.status_bad = false;
                    }
                }
            }
            Ok(Some(code)) => {
                self.child = None;
                self.room = None;
                let net = self.last_net_line().unwrap_or_default();
                match code.code() {
                    Some(0) if net.contains("ha salido") => self.set_status("El otro jugador ha salido.", false),
                    Some(0) => self.set_status("La partida ha terminado.", false),
                    Some(2) => self.set_status(&format!("No se pudo empezar: {net}"), true),
                    Some(4) => self.set_status("El otro jugador dejó de contestar.", true),
                    Some(c) => self.set_status(&format!("El juego se cerró con el código {c} (mira moh.log)."), true),
                    None => self.set_status("El juego se cerró.", true),
                }
            }
            Err(e) => {
                self.child = None;
                self.set_status(&format!("No sé qué ha pasado con el juego: {e}"), true);
            }
        }
    }
}

impl eframe::App for App {
    fn logic(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        self.poll();
        let want = match self.s.mode {
            Mode::Join if self.child.is_none() && self.s.relay => {
                Some(Want::Relay(self.s.relay_addr.trim().to_string())).filter(|_| !self.s.relay_addr.trim().is_empty())
            }
            Mode::Join if self.child.is_none() => Some(Want::Lan),
            _ => None,
        };
        let mut s = self.search.lock().unwrap();
        if s.want != want {
            s.want = want.clone();
        }
        drop(s);
        if want.is_some() {
            ctx.request_repaint_after(Duration::from_millis(500));
        }
        if self.child.is_some() {
            ctx.request_repaint_after(Duration::from_millis(300));
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = ui.ctx().clone();
        let running = self.child.is_some();
        egui::CentralPanel::default().show(ui, |ui| {
            ui.heading("Medal of Honor");
            ui.label("Puerto nativo para Windows");
            ui.add_space(8.0);

            ui.add_enabled_ui(!running, |ui| {
                ui.group(|ui| {
                    ui.set_width(ui.available_width());
                    ui.strong("Cómo jugar");
                    ui.radio_value(&mut self.s.mode, Mode::Local, "Jugar (el menú del juego: campaña o en red)");
                    ui.radio_value(&mut self.s.mode, Mode::Host, "Crear partida en red desde aquí (jugador 1)");
                    ui.radio_value(&mut self.s.mode, Mode::Join, "Unirse a una partida en red desde aquí (jugador 2)");
                    ui.add_space(4.0);
                    match self.s.mode {
                        Mode::Local => {
                            ui.label(
                                "Al abrirse, el juego pregunta: la campaña (el juego original, también para dos en este                                  PC) o jugar en red, con la lista de partidas, crear una o unirse con un código o una                                  dirección.",
                            );
                            ui.label("El jugador 2 usa el segundo mando, o las teclas I J K L, N, M, H, U, Y.");
                        }
                        Mode::Host => {
                            relay_ui(ui, &mut self.s);
                            egui::Grid::new("host").num_columns(2).show(ui, |ui| {
                                if self.s.relay {
                                    ui.label("Nombre de la partida:");
                                    ui.add(
                                        egui::TextEdit::singleline(&mut self.s.room_name)
                                            .hint_text("Partida de …")
                                            .desired_width(200.0),
                                    );
                                    ui.end_row();
                                    ui.label("");
                                    ui.checkbox(&mut self.s.room_private, "Privada (no sale en la lista; solo con el código)");
                                    ui.end_row();
                                }
                                if !self.s.relay {
                                    ui.label("Puerto:");
                                    ui.add(egui::TextEdit::singleline(&mut self.s.host_port).desired_width(80.0));
                                    ui.end_row();
                                    ui.label("Tus direcciones:");
                                    ui.vertical(|ui| {
                                        let ifaces = self.search.lock().unwrap().ifaces.clone();
                                        match ifaces {
                                            None => {
                                                ui.label("Mirando las redes de este PC…");
                                            }
                                            Some(i) if netif::reachable(&i).next().is_none() => {
                                                ui.label("Este PC no está en ninguna red.");
                                            }
                                            Some(i) => {
                                                for f in netif::reachable(&i) {
                                                    ui.horizontal(|ui| {
                                                        let a = format!("{}:{}", f.ip, self.s.host_port.trim());
                                                        ui.monospace(&a);
                                                        ui.label(f.label());
                                                        if ui.small_button("Copiar").clicked() {
                                                            ctx.copy_text(a);
                                                        }
                                                    });
                                                }
                                            }
                                        }
                                    });
                                    ui.end_row();
                                }
                                ui.label("Retardo de los mandos:");
                                ui.horizontal(|ui| {
                                    let mut auto = self.s.delay == 0;
                                    if ui.checkbox(&mut auto, "Automático").changed() {
                                        self.s.delay = if auto { 0 } else { 6 };
                                    }
                                    if !auto {
                                        ui.add(egui::Slider::new(&mut self.s.delay, 2..=20).suffix(" retrazados"));
                                    }
                                });
                                ui.end_row();
                                ui.label("Rollback:");
                                ui.checkbox(&mut self.s.rollback, "No esperar al otro (en pruebas)");
                                ui.end_row();
                            });
                            ui.label(if self.s.rollback {
                                "Con rollback, cada PC sigue sin esperar a los mandos del otro y, si al llegar no eran \
                                 los que suponía, rehace al momento lo que haya cambiado. Los mandos responden antes, \
                                 sobre todo por Internet."
                                    .to_string()
                            } else if self.s.delay == 0 {
                                "El juego mide la red al empezar y pone el retardo que hace falta para no tener que \
                                 pararse a esperar al otro."
                                    .to_string()
                            } else {
                                format!(
                                    "≈ {} ms. Súbelo si el juego se para a esperar al otro (más distancia, más retardo).",
                                    self.s.delay * 1000 / 60
                                )
                            });
                            if self.s.relay {
                                ui.label(
                                    "Al darle a Jugar, tu partida sale en la lista del servidor y los demás entran con \
                                     un clic. También tiene un código (sale aquí abajo), para pasárselo a alguien.",
                                );
                            } else {
                                ui.label(
                                    "Por Internet: el otro usa tu IP pública, y tienes que abrir el puerto (TCP y UDP) \
                                     en tu router. Windows puede preguntar si dejas pasar al juego por el cortafuegos: \
                                     sí. Sin abrir puertos: por un servidor de partidas.",
                                );
                            }
                            ui.label(
                                "Cuando el otro se una, los dos pasáis a la sala de espera: cada uno elige su uniforme y sus armas (↑↓ elige, ←→ cambia, X o Start, que son Z o Intro: listo) y luego vota el mapa; tú eliges también el límite.",
                            );
                        }
                        Mode::Join if self.s.relay => {
                            relay_ui(ui, &mut self.s);
                            if let Some(code) = self.relay_list(ui) {
                                self.s.room = code;
                                self.launch();
                            }
                            egui::Grid::new("joinr").num_columns(2).show(ui, |ui| {
                                ui.label("O con el código:");
                                ui.add(
                                    egui::TextEdit::singleline(&mut self.s.room).hint_text("ABCD").desired_width(80.0),
                                );
                                ui.end_row();
                            });
                            ui.label("Los dos necesitáis esta misma carpeta (el mismo juego y el mismo disco).");
                            ui.label("El panorámico, el retardo y el rollback los elige el que crea la partida.");
                        }
                        Mode::Join => {
                            relay_ui(ui, &mut self.s);
                            if let Some(addr) = self.lan_list(ui) {
                                self.s.join_ip = addr.ip().to_string();
                                self.s.join_port = addr.port().to_string();
                                self.launch();
                            }
                            egui::Grid::new("join").num_columns(2).show(ui, |ui| {
                                ui.label("O la IP del otro:");
                                ui.add(
                                    egui::TextEdit::singleline(&mut self.s.join_ip)
                                        .hint_text("192.168.1.20")
                                        .desired_width(180.0),
                                );
                                ui.end_row();
                                ui.label("Puerto:");
                                ui.add(egui::TextEdit::singleline(&mut self.s.join_port).desired_width(80.0));
                                ui.end_row();
                            });
                            ui.label("Los dos necesitáis esta misma carpeta (el mismo juego y el mismo disco).");
                            ui.label("El panorámico, el retardo y el rollback los elige el que crea la partida.");
                            ui.label("En la sala eliges tu uniforme y tus armas (X o Start, que son Z o Intro: listo) y votas el mapa.");
                        }
                    }
                });

                ui.add_space(6.0);
                egui::CollapsingHeader::new("Opciones").default_open(true).show(ui, |ui| {
                    ui.checkbox(&mut self.s.mouse, "Ratón y teclado (W A S D, el ratón apunta; F2 lo quita)");
                    if self.s.mouse {
                        ui.horizontal(|ui| {
                            ui.add_space(20.0);
                            ui.label("Sensibilidad:");
                            ui.add(egui::Slider::new(&mut self.s.sens, 0.2..=4.0).fixed_decimals(1));
                            ui.checkbox(&mut self.s.invert, "Invertir");
                        });
                    }
                    ui.add_enabled(
                        self.s.mode != Mode::Join,
                        egui::Checkbox::new(&mut self.s.wide, "Panorámico 16:9 en las misiones"),
                    );
                    ui.checkbox(&mut self.s.console_tex, "Texturas como en la consola (se tuercen al moverse)");
                    ui.checkbox(&mut self.s.no_interp, "Movimiento a 30 imágenes por segundo, como en la consola");
                    ui.add_enabled_ui(self.s.mode != Mode::Join, |ui| {
                        ui.horizontal(|ui| {
                            ui.label("Distancia de dibujo:");
                            ui.add(
                                egui::Slider::new(&mut self.s.draw_dist, 1..=8)
                                    .custom_formatter(|v, _| if v < 1.5 { "consola".into() } else { format!("×{v}") }),
                            );
                        });
                    });
                    ui.horizontal(|ui| {
                        ui.label("Texturas de cerca:");
                        for (v, t) in [(0, "pixeladas"), (1, "nítidas"), (2, "suaves")] {
                            ui.radio_value(&mut self.s.tex_filter, v, t);
                        }
                    });
                    ui.checkbox(&mut self.s.console_fog, "Niebla y cielo como en la consola");
                    ui.add_enabled_ui(!self.s.console_fog, |ui| {
                        ui.checkbox(&mut self.s.no_fog, "Sin niebla (se ve todo lo lejos que llega la distancia de dibujo)");
                    });
                    ui.checkbox(&mut self.s.no_flash_light, "Sin luz de los disparos");
                    ui.horizontal(|ui| {
                        ui.add_enabled_ui(!self.s.soft, |ui| {
                            ui.label("Resolución:");
                            ui.add(
                                egui::Slider::new(&mut self.s.scale, 0..=8)
                                    .custom_formatter(|v, _| if v < 0.5 { "auto".into() } else { format!("×{v}") }),
                            )
                            .on_hover_text("Auto: según la pantalla, con los bordes suavizados");
                        });
                        ui.checkbox(&mut self.s.soft, "Como la consola (sin GPU)");
                    });
                });

                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.label("Disco:");
                    match find_disc(&self.dir, &self.s.disc) {
                        Some(p) => {
                            ui.label(p.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default());
                        }
                        None => {
                            ui.colored_label(ui.visuals().error_fg_color, "no hay ningún .bin en la carpeta");
                        }
                    }
                    if ui.small_button("Elegir…").clicked() {
                        if let Some(p) = rfd::FileDialog::new()
                            .set_title("La imagen del disco (.bin)")
                            .add_filter("Imagen del CD", &["bin"])
                            .pick_file()
                        {
                            self.s.disc = p.to_string_lossy().into_owned();
                            self.s.save(&self.ini());
                        }
                    }
                    if !self.s.disc.is_empty() && ui.small_button("El de la carpeta").clicked() {
                        self.s.disc.clear();
                    }
                });
            });

            ui.add_space(10.0);
            ui.horizontal(|ui| {
                if running {
                    if ui.add_sized([140.0, 32.0], egui::Button::new("Cerrar el juego")).clicked() {
                        if let Some(c) = self.child.as_mut() {
                            let _ = c.kill();
                        }
                    }
                } else if ui.add_sized([140.0, 32.0], egui::Button::new(egui::RichText::new("Jugar").strong())).clicked() {
                    self.launch();
                }
                if ui.button("Ver moh.log").clicked() {
                    let _ = Command::new("notepad").arg(self.log_path()).spawn();
                }
            });
            if let Some(code) = self.room.clone() {
                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    ui.label("Código de la sala:");
                    ui.heading(&code);
                    if ui.small_button("Copiar").clicked() {
                        ctx.copy_text(code.clone());
                    }
                });
            }
            if !self.status.is_empty() {
                ui.add_space(6.0);
                if self.status_bad {
                    ui.colored_label(ui.visuals().error_fg_color, &self.status);
                } else {
                    ui.label(&self.status);
                }
            }
        });
    }

    fn on_exit(&mut self, _gl: Option<&eframe::glow::Context>) {
        self.s.save(&self.ini());
    }
}

/// La casilla del servidor intermedio y su dirección.
fn relay_ui(ui: &mut egui::Ui, s: &mut Settings) {
    ui.checkbox(&mut s.relay, "Por un servidor de partidas (sin abrir puertos en el router)");
    if s.relay {
        ui.horizontal(|ui| {
            ui.add_space(20.0);
            ui.label("Servidor:");
            ui.add(egui::TextEdit::singleline(&mut s.relay_addr).hint_text("servidor.ejemplo:7777").desired_width(200.0));
        });
    }
    ui.add_space(4.0);
}

/// El código de la sala en una línea de moh.log («sala ABCD en el servidor …», sin el «red: »).
fn room_code(line: &str) -> Option<&str> {
    let code = line.strip_prefix("sala ")?.split(' ').next()?;
    (!code.is_empty() && code.chars().all(|c| c.is_ascii_uppercase())).then_some(code)
}

fn main() -> eframe::Result {
    let dir = std::env::current_exe().ok().and_then(|p| p.parent().map(Path::to_path_buf)).unwrap_or_default();
    let s = Settings::load(&dir.join("lanzador.ini"));
    let search: Arc<Mutex<Search>> = Arc::default();
    {
        let search = search.clone();
        std::thread::spawn(move || searcher(search));
    }
    let mut app = App { dir, s, child: None, status: String::new(), status_bad: false, room: None, search };
    if std::env::args().any(|a| a == "--jugar") {
        app.launch();
    }
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([520.0, 620.0])
            .with_title("Medal of Honor — lanzador"),
        ..Default::default()
    };
    eframe::run_native("Medal of Honor — lanzador", options, Box::new(|_cc| Ok(Box::new(app))))
}
