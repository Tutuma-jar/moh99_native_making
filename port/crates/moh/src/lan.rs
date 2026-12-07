//! Buscar partidas en la red local: mientras el anfitrión espera a que alguien se una (conexión directa), contesta a
//! las preguntas que llegan por UDP al puerto `LAN_PORT` (moh_relay::proto), y el lanzador del otro PC las manda a toda
//! la red y enseña las partidas que contestan, para entrar sin escribir la IP. El nombre es el del PC (`MOH_NAME` lo
//! cambia).
//!
//! Va por pregunta y respuesta, y no por anuncios, para que el cortafuegos de Windows no tenga que preguntar por el
//! lanzador: la respuesta entra como contestación a lo que él ha mandado. `MOH_LAN=0` no contesta.

use std::net::{SocketAddr, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

use moh_relay::proto::{lan_reply, LAN_PORT, LAN_QUERY, LAN_VERSION};

/// Contesta mientras no se suelte lo que devuelve. `bind`: la dirección de la partida (se usa su IP y su puerto).
pub fn announce(bind: SocketAddr) -> Option<Stop> {
    if std::env::var("MOH_LAN").is_ok_and(|v| v == "0") {
        return None;
    }
    let addr = SocketAddr::new(bind.ip(), LAN_PORT);
    let sock = match UdpSocket::bind(addr) {
        Ok(s) => s,
        Err(e) => {
            crate::log!("red: no puedo contestar a las búsquedas de la red local en {addr}: {e}");
            return None;
        }
    };
    let _ = sock.set_read_timeout(Some(Duration::from_millis(200)));
    let name = std::env::var("MOH_NAME")
        .or_else(|_| std::env::var("COMPUTERNAME"))
        .unwrap_or_else(|_| "PC".into());
    let reply = lan_reply(bind.port(), &name);
    let stop = Arc::new(AtomicBool::new(false));
    let flag = stop.clone();
    std::thread::spawn(move || {
        let mut buf = [0u8; 64];
        while !flag.load(Ordering::Relaxed) {
            if let Ok((n, from)) = sock.recv_from(&mut buf) {
                if n >= 12 && &buf[..8] == LAN_QUERY && buf[8..12] == LAN_VERSION.to_le_bytes() {
                    let _ = sock.send_to(&reply, from);
                }
            }
        }
    });
    crate::log!("red: la partida se ve en la red local como «{name}»");
    Some(Stop(stop))
}

/// Deja de contestar al soltarse.
pub struct Stop(Arc<AtomicBool>);

impl Drop for Stop {
    fn drop(&mut self) {
        self.0.store(true, Ordering::Relaxed);
    }
}
