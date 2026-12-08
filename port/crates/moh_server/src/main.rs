//! La ventana del servidor de partidas: el servidor de crates/moh_relay con lo necesario para encenderlo en un PC de
//! casa sin tocar nada técnico.
//!
//! - El nombre (el que ven los jugadores en la lista del lanzador) y el puerto; se guardan en `servidor.ini`, junto al
//!   ejecutable (el mismo que lee `moh_relay` sin ventana).
//! - Al encender: pide al router que abra el puerto en TCP y UDP (UPnP) y le pregunta su IP pública, que enseña como la
//!   dirección para los jugadores. Si el router no tiene una IP pública (CG-NAT), lo dice: desde Internet no se llega.
//!   Al apagar, cierra lo que abrió.
//! - El cortafuegos de Windows: mira si deja entrar al servidor y, si no, lo arregla con un botón (pide permiso de
//!   administrador).
//! - Las salas abiertas y lo que va pasando.
//!
//! `--encender` (o «Encender al abrir») lo enciende nada más abrirse.
#![windows_subsystem = "windows"]

use eframe::egui;
use moh_relay::config::{self, Config};
use moh_relay::server::{self, RoomStatus, Server};
use moh_relay::netif::{self, Iface};
use moh_relay::upnp;
use std::collections::VecDeque;
use std::net::SocketAddr;
use std::os::windows::process::CommandExt;
use std::path::PathBuf;
use std::process::Command;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

/// Sin ventana de consola para netsh y PowerShell.
const CREATE_NO_WINDOW: u32 = 0x0800_0000;
const RULE: &str = "Servidor de Medal of Honor";
const LOG_LINES: usize = 300;

/// Lo que se sabe del router.
#[derive(Default, Clone)]
struct Router {
    /// Qué está haciendo o qué ha pasado.
    status: String,
    bad: bool,
    /// La dirección para los jugadores por Internet.
    public: Option<String>,
    /// Abierto por nosotros: para cerrarlo al apagar.
    opened: Option<(upnp::Gateway, u16)>,
}

#[derive(Clone, Copy, PartialEq)]
enum Firewall {
    Checking,
    Allowed,
    /// Hay una regla que lo bloquea (se pulsó Cancelar en el aviso de Windows).
    Blocked,
    Missing,
    Unknown,
}

struct App {
    ini: PathBuf,
    cfg: Config,
    port_text: String,
    server: Option<Server>,
    error: Option<String>,
    log: Arc<Mutex<VecDeque<String>>>,
    router: Arc<Mutex<Router>>,
    firewall: Arc<Mutex<Firewall>>,
    /// Las redes de este PC (se piden en otro hilo; tarda un segundo).
    ifaces: Arc<Mutex<Option<Vec<Iface>>>>,
    rooms: Vec<RoomStatus>,
    rooms_at: Instant,
}

fn stamp() -> String {
    let t = SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs());
    // La hora local no está en std: la del registro va en UTC, como la de moh_relay.
    format!("{:02}:{:02}:{:02}", t / 3600 % 24, t / 60 % 60, t % 60)
}

/// Base64 (para pasar un guion a PowerShell sin pelearse con las comillas).
fn base64(bytes: &[u8]) -> String {
    const T: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::new();
    for c in bytes.chunks(3) {
        let n = (c[0] as u32) << 16 | (*c.get(1).unwrap_or(&0) as u32) << 8 | *c.get(2).unwrap_or(&0) as u32;
        for i in 0..4 {
            if i <= c.len() {
                out.push(T[(n >> (18 - 6 * i) & 63) as usize] as char);
            } else {
                out.push('=');
            }
        }
    }
    out
}

/// Un guion de PowerShell como `-EncodedCommand` (UTF-16LE en base64).
fn encoded(script: &str) -> String {
    base64(&script.encode_utf16().flat_map(|u| u.to_le_bytes()).collect::<Vec<u8>>())
}

fn ps_quote(s: &str) -> String {
    format!("'{}'", s.replace('\'', "''"))
}

fn exe_path() -> String {
    std::env::current_exe().map(|p| p.to_string_lossy().into_owned()).unwrap_or_default()
}

/// Las reglas del cortafuegos de entrada para este programa: si alguna lo deja pasar y si alguna lo bloquea.
fn firewall_check() -> Firewall {
    let script = format!(
        "$r = @(Get-NetFirewallApplicationFilter -Program {} -ErrorAction SilentlyContinue | Get-NetFirewallRule | \
         Where-Object {{ $_.Enabled -eq 'True' -and $_.Direction -eq 'Inbound' }}); \
         'allow=' + @($r | Where-Object {{ $_.Action -eq 'Allow' }}).Count + ' block=' + \
         @($r | Where-Object {{ $_.Action -eq 'Block' }}).Count",
        ps_quote(&exe_path())
    );
    let Ok(out) = Command::new("powershell")
        .args(["-NoProfile", "-NonInteractive", "-EncodedCommand", &encoded(&script)])
        .creation_flags(CREATE_NO_WINDOW)
        .output()
    else {
        return Firewall::Unknown;
    };
    let text = String::from_utf8_lossy(&out.stdout);
    let num = |k: &str| {
        text.split_whitespace().find_map(|w| w.strip_prefix(k)).and_then(|n| n.trim().parse::<u32>().ok())
    };
    match (num("allow="), num("block=")) {
        (_, Some(b)) if b > 0 => Firewall::Blocked,
        (Some(a), _) if a > 0 => Firewall::Allowed,
        (Some(_), Some(_)) => Firewall::Missing,
        _ => Firewall::Unknown,
    }
}

/// Quita las reglas de este programa (también las que lo bloquean) y pone una que lo deja entrar. Pide permiso de
/// administrador.
fn firewall_fix() {
    let script = format!(
        "$p = {}; Get-NetFirewallApplicationFilter -Program $p -ErrorAction SilentlyContinue | Get-NetFirewallRule | \
         Remove-NetFirewallRule; New-NetFirewallRule -DisplayName {} -Direction Inbound -Action Allow -Program $p \
         -Profile Any | Out-Null",
        ps_quote(&exe_path()),
        ps_quote(RULE)
    );
    let outer = format!(
        "Start-Process powershell -Verb RunAs -Wait -WindowStyle Hidden -ArgumentList '-NoProfile','-EncodedCommand','{}'",
        encoded(&script)
    );
    let _ = Command::new("powershell")
        .args(["-NoProfile", "-NonInteractive", "-EncodedCommand", &encoded(&outer)])
        .creation_flags(CREATE_NO_WINDOW)
        .status();
}

impl App {
    fn push_log(log: &Mutex<VecDeque<String>>, msg: &str) {
        let mut l = log.lock().unwrap();
        l.push_back(format!("{} {msg}", stamp()));
        while l.len() > LOG_LINES {
            l.pop_front();
        }
    }

    fn check_firewall(&self) {
        *self.firewall.lock().unwrap() = Firewall::Checking;
        let fw = self.firewall.clone();
        std::thread::spawn(move || *fw.lock().unwrap() = firewall_check());
    }

    fn start(&mut self) {
        self.error = None;
        match self.port_text.trim().parse::<u16>() {
            Ok(p) if p > 0 => self.cfg.port = p,
            _ => {
                self.error = Some("El puerto tiene que ser un número entre 1 y 65535.".into());
                return;
            }
        }
        if self.cfg.name.trim().is_empty() {
            self.cfg.name = Config::default().name;
        }
        let _ = self.cfg.save(&self.ini);
        let log = self.log.clone();
        let logger: server::Logger = Arc::new(move |m: &str| App::push_log(&log, m));
        let bind = SocketAddr::from(([0, 0, 0, 0], self.cfg.port));
        match Server::start(server::Config { bind, name: self.cfg.name.clone(), log: logger.clone() }) {
            Ok(s) => self.server = Some(s),
            Err(e) => {
                self.error = Some(format!(
                    "No puedo usar el puerto {}: {e}. ¿Hay otro servidor encendido? Prueba otro puerto.",
                    self.cfg.port
                ));
                return;
            }
        }
        let router = self.router.clone();
        let port = self.cfg.port;
        if !self.cfg.upnp {
            *router.lock().unwrap() = Router {
                status: format!(
                    "Sin abrir el router: para jugar por Internet, abre el puerto {port} (TCP y UDP) en tu router hacia \
                     este PC ({}).",
                    netif::default_ip().map_or_else(|| "?".into(), |ip| ip.to_string())
                ),
                ..Router::default()
            };
            return;
        }
        *router.lock().unwrap() = Router { status: "Buscando el router…".into(), ..Router::default() };
        std::thread::spawn(move || {
            let set = |r: Router| *router.lock().unwrap() = r;
            let g = match upnp::discover(Duration::from_secs(3)) {
                Ok(g) => g,
                Err(e) => {
                    logger(&format!("router: {e}"));
                    return set(Router {
                        status: format!(
                            "No he podido abrir el puerto solo ({e}). Para jugar por Internet, ábrelo a mano en tu \
                             router: {port}, TCP y UDP, hacia este PC. Puede que tu router tenga UPnP apagado."
                        ),
                        bad: true,
                        ..Router::default()
                    });
                }
            };
            let mut errs = Vec::new();
            for p in ["TCP", "UDP"] {
                match g.add_port(p, port, RULE) {
                    Ok(()) => logger(&format!("router: abierto el puerto {port} {p} hacia {}", g.local_ip)),
                    Err(e) => {
                        logger(&format!("router: no abre el puerto {p}: {e}"));
                        errs.push(format!("{p}: {e}"));
                    }
                }
            }
            let opened = errs.len() < 2;
            let reach = g.reach();
            let mut r = Router { opened: opened.then(|| (g.clone(), port)), ..Router::default() };
            if let upnp::Reach::Public(ip) = reach {
                r.public = Some(format!("{ip}:{port}"));
                r.status = if errs.is_empty() {
                    "Puerto abierto en el router.".into()
                } else {
                    r.bad = true;
                    format!("El router no ha abierto todo ({}). Ábrelo a mano.", errs.join("; "))
                };
            } else {
                r.bad = true;
                r.status = reach.explain(port);
            }
            logger(&format!("router: {}", r.status));
            set(r);
        });
    }

    fn stop(&mut self) {
        if let Some(s) = self.server.take() {
            s.stop();
        }
        let mut r = self.router.lock().unwrap();
        if let Some((g, port)) = r.opened.take() {
            let log = self.log.clone();
            // Rápido, que puede ser al cerrar la ventana.
            for p in ["TCP", "UDP"] {
                match g.remove_port(p, port) {
                    Ok(()) => App::push_log(&log, &format!("router: cerrado el puerto {port} {p}")),
                    Err(e) => App::push_log(&log, &format!("router: no cierra el puerto {p}: {e}")),
                }
            }
        }
        *r = Router::default();
        self.rooms.clear();
    }
}

fn copy_row(ui: &mut egui::Ui, label: &str, value: &str) {
    ui.label(label);
    ui.horizontal(|ui| {
        ui.monospace(value);
        if ui.small_button("Copiar").clicked() {
            ui.ctx().copy_text(value.to_string());
        }
    });
    ui.end_row();
}

fn ago(d: Duration) -> String {
    let s = d.as_secs();
    if s < 60 {
        format!("{s} s")
    } else if s < 3600 {
        format!("{} min", s / 60)
    } else {
        format!("{} h {} min", s / 3600, s / 60 % 60)
    }
}

impl eframe::App for App {
    fn logic(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        if let Some(s) = &self.server {
            if self.rooms_at.elapsed() >= Duration::from_millis(500) {
                self.rooms = s.rooms();
                self.rooms_at = Instant::now();
            }
            ctx.request_repaint_after(Duration::from_millis(500));
        } else if *self.firewall.lock().unwrap() == Firewall::Checking {
            ctx.request_repaint_after(Duration::from_millis(300));
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let on = self.server.is_some();
        egui::CentralPanel::default().show(ui, |ui| {
            ui.heading("Servidor de Medal of Honor");
            ui.label("Junta a los jugadores: en el lanzador ven las partidas de este servidor y entran con un clic.");
            ui.add_space(8.0);

            ui.add_enabled_ui(!on, |ui| {
                ui.group(|ui| {
                    ui.set_width(ui.available_width());
                    egui::Grid::new("cfg").num_columns(2).show(ui, |ui| {
                        ui.label("Nombre del servidor:");
                        ui.add(egui::TextEdit::singleline(&mut self.cfg.name).desired_width(260.0));
                        ui.end_row();
                        ui.label("Puerto:");
                        ui.add(egui::TextEdit::singleline(&mut self.port_text).desired_width(80.0));
                        ui.end_row();
                    });
                    ui.checkbox(&mut self.cfg.upnp, "Abrir el puerto en el router solo (UPnP)");
                    ui.checkbox(&mut self.cfg.start, "Encender al abrir esta ventana");
                });
            });
            ui.add_space(6.0);
            ui.horizontal(|ui| {
                let label = if on { "Apagar" } else { "Encender" };
                if ui.add_sized([140.0, 32.0], egui::Button::new(egui::RichText::new(label).strong())).clicked() {
                    if on {
                        self.stop();
                    } else {
                        self.start();
                    }
                }
                if on {
                    ui.colored_label(egui::Color32::from_rgb(80, 170, 80), "Encendido");
                }
            });
            if let Some(e) = &self.error {
                ui.colored_label(ui.visuals().error_fg_color, e);
            }

            if on {
                let r = self.router.lock().unwrap().clone();
                ui.add_space(6.0);
                ui.group(|ui| {
                    ui.set_width(ui.available_width());
                    ui.strong("Dirección para los jugadores");
                    egui::Grid::new("addr").num_columns(2).show(ui, |ui| {
                        if let Some(p) = &r.public {
                            copy_row(ui, "Por Internet:", p);
                        }
                        match self.ifaces.lock().unwrap().as_ref() {
                            None => {
                                ui.label("Redes:");
                                ui.label("mirando las de este PC…");
                                ui.end_row();
                            }
                            Some(i) => {
                                for f in netif::reachable(i) {
                                    copy_row(ui, &format!("{}:", f.label()), &format!("{}:{}", f.ip, self.cfg.port));
                                }
                            }
                        }
                    });
                    ui.label(
                        "En el juego («Jugar en red») o en el lanzador, la dirección de la red que compartas con el \
                         otro: la de tu red local si está en tu casa, la de la VPN (Radmin, ZeroTier…) si estáis en la \
                         misma, la de Internet si no.",
                    );
                    if !r.status.is_empty() {
                        if r.bad {
                            ui.colored_label(ui.visuals().warn_fg_color, &r.status);
                        } else {
                            ui.label(&r.status);
                        }
                    }
                });
            }

            ui.add_space(6.0);
            ui.horizontal(|ui| {
                ui.label("Cortafuegos de Windows:");
                let fw = *self.firewall.lock().unwrap();
                let warn = ui.visuals().warn_fg_color;
                match fw {
                    Firewall::Checking => {
                        ui.label("mirando…");
                    }
                    Firewall::Allowed => {
                        ui.label("deja entrar al servidor.");
                    }
                    Firewall::Blocked => {
                        ui.colored_label(warn, "lo bloquea.");
                    }
                    Firewall::Missing => {
                        ui.colored_label(warn, "aún no lo deja entrar.");
                    }
                    Firewall::Unknown => {
                        ui.label("no lo sé.");
                    }
                }
                if matches!(fw, Firewall::Blocked | Firewall::Missing | Firewall::Unknown)
                    && ui.small_button("Permitir").on_hover_text("Pide permiso de administrador").clicked()
                {
                    *self.firewall.lock().unwrap() = Firewall::Checking;
                    let fw = self.firewall.clone();
                    std::thread::spawn(move || {
                        firewall_fix();
                        *fw.lock().unwrap() = firewall_check();
                    });
                }
            });

            if on {
                ui.add_space(6.0);
                ui.strong(format!("Salas ({})", self.rooms.len()));
                if self.rooms.is_empty() {
                    ui.label("Ninguna todavía.");
                } else {
                    egui::Grid::new("rooms").num_columns(5).striped(true).show(ui, |ui| {
                        for h in ["Código", "Nombre", "Jugadores", "", "Abierta hace"] {
                            ui.strong(h);
                        }
                        ui.end_row();
                        for r in &self.rooms {
                            ui.monospace(&r.info.code);
                            ui.label(&r.info.name);
                            ui.label(format!("{}/{}", r.info.players, r.info.max));
                            ui.label(if r.public { "en la lista" } else { "privada" });
                            ui.label(ago(r.age));
                            ui.end_row();
                        }
                    });
                }
            }

            ui.add_space(6.0);
            egui::CollapsingHeader::new("Registro").default_open(true).show(ui, |ui| {
                egui::ScrollArea::vertical().max_height(180.0).stick_to_bottom(true).show(ui, |ui| {
                    for l in self.log.lock().unwrap().iter() {
                        ui.monospace(l);
                    }
                });
            });
        });
    }

    fn on_exit(&mut self, _gl: Option<&eframe::glow::Context>) {
        self.stop();
        let _ = self.cfg.save(&self.ini);
    }
}

fn main() -> eframe::Result {
    let ini = config::default_path();
    let cfg = Config::load(&ini);
    let mut app = App {
        ini,
        port_text: cfg.port.to_string(),
        cfg,
        server: None,
        error: None,
        log: Arc::default(),
        router: Arc::default(),
        firewall: Arc::new(Mutex::new(Firewall::Checking)),
        ifaces: Arc::default(),
        rooms: Vec::new(),
        rooms_at: Instant::now(),
    };
    app.check_firewall();
    {
        let ifaces = app.ifaces.clone();
        std::thread::spawn(move || *ifaces.lock().unwrap() = Some(netif::list()));
    }
    if app.cfg.start || std::env::args().any(|a| a == "--encender") {
        app.start();
    }
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([560.0, 640.0])
            .with_title("Servidor de Medal of Honor"),
        ..Default::default()
    };
    eframe::run_native("Servidor de Medal of Honor", options, Box::new(|_cc| Ok(Box::new(app))))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn base64_matches_powershell() {
        assert_eq!(base64(b"Man"), "TWFu");
        assert_eq!(base64(b"Ma"), "TWE=");
        assert_eq!(base64(b"M"), "TQ==");
        // [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes("dir"))
        assert_eq!(encoded("dir"), "ZABpAHIA");
    }
}
