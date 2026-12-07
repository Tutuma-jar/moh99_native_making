//! `servidor.ini`, junto al ejecutable: lo que se elige en la ventana del servidor y lo que lee el servidor sin ventana.
//!
//! ```text
//! puerto=7777
//! nombre=Servidor de Pablo
//! upnp=1
//! encender=0
//! ```

use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq)]
pub struct Config {
    pub port: u16,
    pub name: String,
    /// Pedir al router que abra el puerto al encender.
    pub upnp: bool,
    /// La ventana enciende el servidor nada más abrirse.
    pub start: bool,
}

impl Default for Config {
    fn default() -> Self {
        let who = std::env::var("COMPUTERNAME").or_else(|_| std::env::var("HOSTNAME")).unwrap_or_default();
        let name = if who.is_empty() { "Servidor de Medal of Honor".into() } else { format!("Servidor de {who}") };
        Config { port: 7777, name, upnp: true, start: false }
    }
}

/// `servidor.ini` junto al ejecutable.
pub fn default_path() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.join("servidor.ini")))
        .unwrap_or_else(|| PathBuf::from("servidor.ini"))
}

impl Config {
    pub fn load(path: &Path) -> Config {
        let mut c = Config::default();
        let Ok(text) = std::fs::read_to_string(path) else { return c };
        for line in text.lines() {
            let Some((k, v)) = line.split_once('=') else { continue };
            let v = v.trim();
            match k.trim() {
                "puerto" => c.port = v.parse().unwrap_or(c.port),
                "nombre" => c.name = v.to_string(),
                "upnp" => c.upnp = v == "1",
                "encender" => c.start = v == "1",
                _ => {}
            }
        }
        c
    }

    pub fn save(&self, path: &Path) -> std::io::Result<()> {
        std::fs::write(
            path,
            format!(
                "puerto={}\nnombre={}\nupnp={}\nencender={}\n",
                self.port, self.name, self.upnp as u8, self.start as u8
            ),
        )
    }
}
