//! El servidor de partidas sin ventana: `moh_relay [puerto | ip:puerto] [--nombre "Nombre"] [--upnp]`; `moh_relay
//! --router` solo mira el router (si deja abrir puertos y si su IP es pública), sin abrir nada.
//!
//! Lo que no se dice en la línea de órdenes sale de `servidor.ini`, junto al ejecutable (config.rs), si lo hay; si no,
//! puerto 7777, sin abrir el router. Escribe lo que pasa en la consola. Para un servidor Linux:
//! `cargo build --release -p moh_relay --target x86_64-unknown-linux-gnu`.

use std::net::SocketAddr;
use std::sync::Arc;
use std::time::{SystemTime, UNIX_EPOCH};

use moh_relay::config::{self, Config};
use moh_relay::server::{self, Server};
use moh_relay::upnp;

fn stamp() -> String {
    let t = SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs());
    format!("[{:02}:{:02}:{:02}]", t / 3600 % 24, t / 60 % 60, t % 60)
}

fn usage() -> ! {
    eprintln!("uso: moh_relay [puerto | ip:puerto] [--nombre \"Nombre\"] [--upnp]   o   moh_relay --router");
    std::process::exit(2);
}

/// `--router`: dice si se encuentra el router, si deja abrir puertos y si su IP es pública; no abre nada.
fn check_router() -> ! {
    match upnp::discover(std::time::Duration::from_secs(3)) {
        Ok(g) => {
            println!("router: encontrado; este PC es {} en su red y el router deja abrir puertos", g.local_ip);
            println!("router: {}", g.reach().explain(7777));
        }
        Err(e) => println!("router: {e}"),
    }
    std::process::exit(0);
}

fn main() {
    if std::env::args().any(|a| a == "--redes") {
        for i in moh_relay::netif::list() {
            println!("{:<16} /{:<3} {}", i.ip, i.prefix, i.label());
        }
        return;
    }
    if std::env::args().any(|a| a == "--router") {
        check_router();
    }
    let ini = config::default_path();
    let mut cfg = if ini.exists() { Config::load(&ini) } else { Config { upnp: false, ..Config::default() } };
    let mut bind: Option<SocketAddr> = None;
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        match a.as_str() {
            "--nombre" => cfg.name = args.next().unwrap_or_else(|| usage()),
            "--upnp" => cfg.upnp = true,
            "-h" | "--help" => usage(),
            _ => match a.parse::<u16>() {
                Ok(p) => cfg.port = p,
                Err(_) => {
                    let sa: SocketAddr = a.parse().unwrap_or_else(|_| usage());
                    cfg.port = sa.port();
                    bind = Some(sa);
                }
            },
        }
    }
    let bind = bind.unwrap_or_else(|| SocketAddr::from(([0, 0, 0, 0], cfg.port)));
    let log: server::Logger = Arc::new(|m: &str| println!("{} {m}", stamp()));
    let server = Server::start(server::Config { bind, name: cfg.name.clone(), log: log.clone() }).unwrap_or_else(|e| {
        eprintln!("no puedo escuchar en {bind}: {e}");
        std::process::exit(2);
    });
    if cfg.upnp {
        match upnp::discover(std::time::Duration::from_secs(3)) {
            Ok(g) => {
                for p in ["TCP", "UDP"] {
                    match g.add_port(p, cfg.port, "Servidor de Medal of Honor") {
                        Ok(()) => log(&format!("router: abierto el puerto {} {p} hacia {}", cfg.port, g.local_ip)),
                        Err(e) => log(&format!("router: no abre el puerto {p}: {e}")),
                    }
                }
                log(&format!("router: {}", g.reach().explain(cfg.port)));
            }
            Err(e) => log(&format!("router: {e}")),
        }
    }
    // Hasta que se cierre la consola.
    let _keep = server;
    loop {
        std::thread::park();
    }
}
