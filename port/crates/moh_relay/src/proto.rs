//! El protocolo del servidor de partidas y de la búsqueda en la red local, compartido por el juego (moh), el lanzador
//! y el servidor. Solo la biblioteca estándar.
//!
//! **Servidor** (TCP y UDP en el mismo puerto):
//! - Por TCP, mensajes con su longitud (u32) delante. El primero, del cliente: `MAGIC`, `VERSION` (u32) y una petición:
//!   - `C`: crear una sala; máximo de jugadores (u8), nombre (texto) y si sale en la lista (u8);
//!   - `J`: unirse a una sala; su código (texto);
//!   - `L`: la lista de salas; el servidor contesta `S`, su nombre (texto), cuántas (u16) y cada una (`RoomInfo`), y
//!     cierra.
//!   A `C` y `J` contesta `O`, el puesto (u8), el código (texto) y la ficha para UDP (u64), o `E` y por qué no.
//! - Luego, del cliente: destino (u8; `ALL`, a todos los demás) y el mensaje; del servidor: quién lo manda (u8) y el
//!   mensaje. Con quién lo manda `RELAY`, es un aviso del servidor: `+` y el puesto (ha entrado alguien) o `-` y el
//!   puesto (se ha ido).
//! - Por UDP: del cliente, la ficha (u64), el destino (u8) y el datagrama; del servidor, quién lo manda (u8) y el
//!   datagrama. Con destino `RELAY` y sin datagrama, el servidor aprende desde dónde manda el cliente y contesta `RELAY`.
//!
//! Los mensajes son los mismos bytes que irán por WebSocket cuando se juegue en el navegador: cada mensaje TCP, un
//! mensaje WebSocket (sin la longitud delante).
//!
//! Texto: u16 de longitud y UTF-8.
//!
//! **Red local** (UDP, puerto `LAN_PORT`): el lanzador pregunta a toda la red `LAN_QUERY` y `LAN_VERSION` (u32); el
//! anfitrión que espera a alguien contesta `LAN_REPLY`, `LAN_VERSION`, el puerto de la partida (u16) y el nombre del PC
//! (texto).

use std::io::{self, ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpStream, ToSocketAddrs, UdpSocket};
use std::time::{Duration, Instant};

pub const MAGIC: &[u8; 8] = b"MOHRELAY";
pub const VERSION: u32 = 2;
/// Destino: todos los demás de la sala.
pub const ALL: u8 = 0xFF;
/// Quién lo manda: el servidor (o destino: el servidor).
pub const RELAY: u8 = 0xFE;
/// Jugadores como mucho en una sala.
pub const MAX_PLAYERS: u8 = 16;
/// Largo máximo del nombre de una sala o de un servidor.
pub const MAX_NAME: usize = 40;

pub const LAN_PORT: u16 = 7778;
pub const LAN_QUERY: &[u8; 8] = b"MOHLANQ?";
pub const LAN_REPLY: &[u8; 8] = b"MOHLANR!";
pub const LAN_VERSION: u32 = 1;

// --- Mensajes con su longitud delante.

pub fn write_msg(s: &mut TcpStream, body: &[u8]) -> io::Result<()> {
    let mut m = Vec::with_capacity(4 + body.len());
    m.extend_from_slice(&(body.len() as u32).to_le_bytes());
    m.extend_from_slice(body);
    s.write_all(&m)
}

pub fn read_msg(s: &mut TcpStream) -> io::Result<Vec<u8>> {
    let mut n = [0u8; 4];
    s.read_exact(&mut n)?;
    let n = u32::from_le_bytes(n) as usize;
    if n > 1 << 20 {
        return Err(io::Error::new(ErrorKind::InvalidData, "mensaje demasiado grande"));
    }
    let mut b = vec![0u8; n];
    s.read_exact(&mut b)?;
    Ok(b)
}

/// Lector de un mensaje.
pub struct Cur<'a>(pub &'a [u8]);

impl Cur<'_> {
    pub fn take(&mut self, n: usize) -> Option<&[u8]> {
        if self.0.len() < n {
            return None;
        }
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        Some(a)
    }
    pub fn u8(&mut self) -> Option<u8> {
        Some(self.take(1)?[0])
    }
    pub fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes(self.take(2)?.try_into().ok()?))
    }
    pub fn u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    pub fn i32(&mut self) -> Option<i32> {
        Some(i32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    pub fn u64(&mut self) -> Option<u64> {
        Some(u64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }
    pub fn str(&mut self) -> Option<String> {
        let n = self.u16()? as usize;
        Some(String::from_utf8_lossy(self.take(n)?).into_owned())
    }
}

pub fn put_str(out: &mut Vec<u8>, s: &str) {
    out.extend_from_slice(&(s.len() as u16).to_le_bytes());
    out.extend_from_slice(s.as_bytes());
}

/// Un nombre que se puede enseñar: sin caracteres de control y no muy largo.
pub fn clean_name(s: &str) -> String {
    s.chars().filter(|c| !c.is_control()).take(MAX_NAME).collect::<String>().trim().to_string()
}

/// Lo que pide un cliente al entrar en el servidor.
#[derive(Clone, Debug, PartialEq)]
pub enum Ask {
    Create { max: u8, name: String, public: bool },
    Join(String),
    List,
}

impl Ask {
    pub fn encode(&self) -> Vec<u8> {
        let mut m = MAGIC.to_vec();
        m.extend_from_slice(&VERSION.to_le_bytes());
        match self {
            Ask::Create { max, name, public } => {
                m.push(b'C');
                m.push(*max);
                put_str(&mut m, name);
                m.push(*public as u8);
            }
            Ask::Join(code) => {
                m.push(b'J');
                put_str(&mut m, code);
            }
            Ask::List => m.push(b'L'),
        }
        m
    }

    pub fn decode(m: &[u8]) -> Result<Ask, String> {
        let mut c = Cur(m);
        if c.take(8) != Some(MAGIC) {
            return Err("no es un moh".into());
        }
        let v = c.u32().ok_or("petición corta")?;
        if v != VERSION {
            return Err(format!("versión {v} del protocolo; el servidor habla la {VERSION} (¿juego o servidor viejo?)"));
        }
        let ask = (|| {
            Some(match c.u8()? {
                b'C' => Ask::Create {
                    max: c.u8()?.clamp(2, MAX_PLAYERS),
                    name: clean_name(&c.str()?),
                    public: c.u8()? != 0,
                },
                b'J' => Ask::Join(c.str()?.trim().to_ascii_uppercase()),
                b'L' => Ask::List,
                _ => return None,
            })
        })();
        ask.ok_or_else(|| "petición que no entiendo".into())
    }
}

/// Una sala de la lista.
#[derive(Clone, Debug, PartialEq)]
pub struct RoomInfo {
    pub code: String,
    pub name: String,
    pub players: u8,
    pub max: u8,
}

pub fn encode_list(server: &str, rooms: &[RoomInfo]) -> Vec<u8> {
    let mut m = vec![b'S'];
    put_str(&mut m, server);
    m.extend_from_slice(&(rooms.len() as u16).to_le_bytes());
    for r in rooms {
        put_str(&mut m, &r.code);
        put_str(&mut m, &r.name);
        m.push(r.players);
        m.push(r.max);
    }
    m
}

pub fn decode_list(m: &[u8]) -> Option<(String, Vec<RoomInfo>)> {
    let mut c = Cur(m);
    if c.u8()? != b'S' {
        return None;
    }
    let server = c.str()?;
    let n = c.u16()?;
    let mut rooms = Vec::with_capacity(n as usize);
    for _ in 0..n {
        rooms.push(RoomInfo { code: c.str()?, name: c.str()?, players: c.u8()?, max: c.u8()? });
    }
    Some((server, rooms))
}

/// La contestación a `C` o `J`: puesto, código y ficha.
pub fn encode_ok(slot: u8, code: &str, token: u64) -> Vec<u8> {
    let mut r = vec![b'O', slot];
    put_str(&mut r, code);
    r.extend_from_slice(&token.to_le_bytes());
    r
}

pub fn encode_err(why: &str) -> Vec<u8> {
    let mut r = vec![b'E'];
    r.extend_from_slice(why.as_bytes());
    r
}

pub fn decode_reply(m: &[u8]) -> Result<(u8, String, u64), String> {
    match m.split_first() {
        Some((b'O', r)) => {
            let mut c = Cur(r);
            (|| Some((c.u8()?, c.str()?, c.u64()?)))().ok_or_else(|| "respuesta corta".into())
        }
        Some((b'E', why)) => Err(String::from_utf8_lossy(why).into_owned()),
        _ => Err("respuesta que no entiendo".into()),
    }
}

pub fn resolve(addr: &str) -> Result<SocketAddr, String> {
    addr.trim()
        .to_socket_addrs()
        .ok()
        .and_then(|mut a| a.next())
        .ok_or_else(|| format!("no encuentro el servidor «{}» (nombre:puerto o ip:puerto)", addr.trim()))
}

/// Pide al servidor `addr` su nombre y sus salas abiertas.
pub fn fetch_list(addr: &str, timeout: Duration) -> Result<(String, Vec<RoomInfo>), String> {
    let sa = resolve(addr)?;
    let mut tcp = TcpStream::connect_timeout(&sa, timeout).map_err(|e| format!("no contesta: {e}"))?;
    let _ = tcp.set_read_timeout(Some(timeout));
    write_msg(&mut tcp, &Ask::List.encode()).map_err(|e| e.to_string())?;
    let m = read_msg(&mut tcp).map_err(|e| format!("no contesta: {e}"))?;
    if let Some(l) = decode_list(&m) {
        return Ok(l);
    }
    Err(decode_reply(&m).err().unwrap_or_else(|| "respuesta que no entiendo".into()))
}

/// Una partida de la red local.
#[derive(Clone, Debug, PartialEq)]
pub struct LanGame {
    pub addr: SocketAddr,
    pub name: String,
}

pub fn lan_reply(port: u16, name: &str) -> Vec<u8> {
    let mut r = LAN_REPLY.to_vec();
    r.extend_from_slice(&LAN_VERSION.to_le_bytes());
    r.extend_from_slice(&port.to_le_bytes());
    put_str(&mut r, &clean_name(name));
    r
}

/// Pregunta a toda la red local (y a este PC) qué partidas esperan a alguien; junta lo que contesta en `wait`.
/// `local_ip`: la de este PC, para preguntar también a su subred (x.y.z.255), por si la difusión general sale por otra
/// interfaz.
pub fn lan_search(local_ip: Option<std::net::Ipv4Addr>, wait: Duration) -> Vec<LanGame> {
    let Ok(sock) = UdpSocket::bind(("0.0.0.0", 0)) else { return Vec::new() };
    let _ = sock.set_broadcast(true);
    let _ = sock.set_read_timeout(Some(Duration::from_millis(50)));
    let mut q = LAN_QUERY.to_vec();
    q.extend_from_slice(&LAN_VERSION.to_le_bytes());
    let mut targets: Vec<SocketAddr> =
        vec![SocketAddr::from(([255, 255, 255, 255], LAN_PORT)), SocketAddr::from(([127, 0, 0, 1], LAN_PORT))];
    if let Some(ip) = local_ip {
        let o = ip.octets();
        targets.push(SocketAddr::from(([o[0], o[1], o[2], 255], LAN_PORT)));
    }
    for t in &targets {
        let _ = sock.send_to(&q, t);
    }
    let mut found: Vec<LanGame> = Vec::new();
    let mut buf = [0u8; 256];
    let t0 = Instant::now();
    while t0.elapsed() < wait {
        let Ok((n, from)) = sock.recv_from(&mut buf) else { continue };
        let mut c = Cur(&buf[..n]);
        let got = (|| {
            if c.take(8)? != LAN_REPLY || c.u32()? != LAN_VERSION {
                return None;
            }
            Some((c.u16()?, c.str()?))
        })();
        if let Some((port, name)) = got {
            // El mismo PC contesta por 127.0.0.1 y por su IP: mejor la IP, que es la que vale para el otro.
            let addr = SocketAddr::new(from.ip(), port);
            found.retain(|g| !(g.addr.port() == port && g.name == name && g.addr.ip().is_loopback()));
            if !found.iter().any(|g| g.addr.port() == port && g.name == name) {
                found.push(LanGame { addr, name });
            }
        }
    }
    found
}
