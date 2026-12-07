//! El servidor intermedio de la red: `moh_relay [puerto | ip:puerto]` (7777 si no se dice), TCP y UDP en ese puerto.
//!
//! Cada partida es una sala: la crea el anfitrión (`MOH_RELAY=servidor:puerto` y `MOH_HOST`), que recibe un código de
//! cuatro letras, y los demás entran con él (`MOH_RELAY` y `MOH_JOIN=código`). El servidor no sabe nada del juego: solo
//! reenvía lo que uno manda a los demás de su sala, los mensajes por TCP y los datagramas por UDP, y avisa cuando
//! alguien entra o sale. El protocolo está en port/crates/moh/src/link.rs (`RELAY_VERSION`). Una sala se borra cuando
//! se va el último.

use std::collections::HashMap;
use std::io::{self, ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpListener, TcpStream, UdpSocket};
use std::sync::{Arc, Mutex};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

const MAGIC: &[u8; 8] = b"MOHRELAY";
const VERSION: u32 = 1;
const ALL: u8 = 0xFF;
const RELAY: u8 = 0xFE;
/// Jugadores como mucho en una sala.
const MAX_PLAYERS: u8 = 16;
/// Letras de los códigos (sin I ni O, que se confunden con 1 y 0).
const CODE_CHARS: &[u8] = b"ABCDEFGHJKLMNPQRSTUVWXYZ";

macro_rules! log {
    ($($a:tt)*) => {{
        let t = SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs());
        println!("[{:02}:{:02}:{:02}] {}", t / 3600 % 24, t / 60 % 60, t % 60, format!($($a)*));
    }};
}

struct Member {
    /// Para escribirle (la lectura va en su hilo).
    tcp: TcpStream,
    /// Desde dónde manda por UDP (lo dice su primer datagrama).
    udp: Option<SocketAddr>,
    token: u64,
}

struct Room {
    members: Vec<Option<Member>>,
}

#[derive(Default)]
struct State {
    rooms: HashMap<String, Room>,
    /// Ficha UDP → sala y puesto.
    tokens: HashMap<u64, (String, u8)>,
    rng: u64,
}

impl State {
    fn rand(&mut self) -> u64 {
        if self.rng == 0 {
            self.rng = SystemTime::now().duration_since(UNIX_EPOCH).map_or(1, |d| d.as_nanos() as u64) | 1;
        }
        self.rng ^= self.rng << 13;
        self.rng ^= self.rng >> 7;
        self.rng ^= self.rng << 17;
        self.rng
    }

    fn new_code(&mut self) -> String {
        loop {
            let r = self.rand();
            let code: String =
                (0..4).map(|i| CODE_CHARS[(r >> (i * 8)) as usize % CODE_CHARS.len()] as char).collect();
            if !self.rooms.contains_key(&code) {
                return code;
            }
        }
    }

    /// Manda por TCP a `dst` (o a todos menos `src`) de la sala `code`: quién lo manda y el mensaje.
    fn forward_msg(&mut self, code: &str, src: u8, dst: u8, body: &[u8]) {
        let Some(room) = self.rooms.get_mut(code) else { return };
        let mut m = Vec::with_capacity(5 + body.len());
        m.extend_from_slice(&(body.len() as u32 + 1).to_le_bytes());
        m.push(src);
        m.extend_from_slice(body);
        for (i, slot) in room.members.iter_mut().enumerate() {
            let Some(mem) = slot else { continue };
            if i as u8 != src && (dst == ALL || dst == i as u8) {
                // Si no se le puede escribir, su hilo verá que se ha ido.
                let _ = mem.tcp.write_all(&m);
            }
        }
    }
}

type Shared = Arc<Mutex<State>>;

fn read_msg(s: &mut TcpStream) -> io::Result<Vec<u8>> {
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

fn write_msg(s: &mut TcpStream, body: &[u8]) -> io::Result<()> {
    s.write_all(&(body.len() as u32).to_le_bytes())?;
    s.write_all(body)
}

/// Qué pide el cliente al entrar: crear una sala (de cuántos) o unirse (a qué código).
enum Ask {
    Create(u8),
    Join(String),
}

fn parse_hello(m: &[u8]) -> Result<Ask, String> {
    if m.len() < 13 || &m[..8] != MAGIC {
        return Err("no es un moh".into());
    }
    let v = u32::from_le_bytes(m[8..12].try_into().unwrap());
    if v != VERSION {
        return Err(format!("versión {v} del protocolo; el servidor habla la {VERSION}"));
    }
    match (m[12], &m[13..]) {
        (b'C', [n]) => Ok(Ask::Create((*n).clamp(2, MAX_PLAYERS))),
        (b'J', [a, b, code @ ..]) if code.len() == u16::from_le_bytes([*a, *b]) as usize => {
            Ok(Ask::Join(String::from_utf8_lossy(code).trim().to_ascii_uppercase()))
        }
        _ => Err("petición que no entiendo".into()),
    }
}

fn client(state: Shared, mut tcp: TcpStream, from: SocketAddr) {
    let _ = tcp.set_nodelay(true);
    let _ = tcp.set_read_timeout(Some(Duration::from_secs(10)));
    let _ = tcp.set_write_timeout(Some(Duration::from_secs(5)));
    let ask = match read_msg(&mut tcp).map_err(|e| e.to_string()).and_then(|m| parse_hello(&m)) {
        Ok(a) => a,
        Err(why) => {
            log!("{from}: {why}");
            let mut r = vec![b'E'];
            r.extend_from_slice(why.as_bytes());
            let _ = write_msg(&mut tcp, &r);
            return;
        }
    };
    let Ok(writer) = tcp.try_clone() else { return };
    // Entrar en la sala.
    let joined = {
        let mut st = state.lock().unwrap();
        let token = st.rand();
        let place = match ask {
            Ask::Create(max) => {
                let code = st.new_code();
                let mut members: Vec<Option<Member>> = (0..max).map(|_| None).collect();
                members[0] = Some(Member { tcp: writer, udp: None, token });
                st.rooms.insert(code.clone(), Room { members });
                log!("{from}: crea la sala {code} (hasta {max})");
                Ok((code, 0u8))
            }
            Ask::Join(code) => match st.rooms.get_mut(&code) {
                None => Err(format!("no hay ninguna sala {code}")),
                Some(room) => match room.members.iter().position(Option::is_none) {
                    None => Err(format!("la sala {code} está llena")),
                    Some(i) => {
                        room.members[i] = Some(Member { tcp: writer, udp: None, token });
                        log!("{from}: entra en la sala {code} (puesto {i})");
                        Ok((code, i as u8))
                    }
                },
            },
        };
        match place {
            Ok((code, slot)) => {
                st.tokens.insert(token, (code.clone(), slot));
                let mut r = vec![b'O', slot];
                r.extend_from_slice(&(code.len() as u16).to_le_bytes());
                r.extend_from_slice(code.as_bytes());
                r.extend_from_slice(&token.to_le_bytes());
                if write_msg(&mut tcp, &r).is_ok() {
                    st.forward_msg(&code, RELAY, ALL, &[b'+', slot]);
                }
                Ok((code, slot, token))
            }
            Err(why) => Err(why),
        }
    };
    let (code, slot, token) = match joined {
        Ok(j) => j,
        Err(why) => {
            log!("{from}: {why}");
            let mut r = vec![b'E'];
            r.extend_from_slice(why.as_bytes());
            let _ = write_msg(&mut tcp, &r);
            return;
        }
    };
    // Lo que mande, a quien diga; hasta que se vaya.
    let _ = tcp.set_read_timeout(None);
    while let Ok(m) = read_msg(&mut tcp) {
        if let Some((&dst, body)) = m.split_first() {
            state.lock().unwrap().forward_msg(&code, slot, dst, body);
        }
    }
    let mut st = state.lock().unwrap();
    st.tokens.remove(&token);
    let empty = st.rooms.get_mut(&code).is_none_or(|room| {
        room.members[slot as usize] = None;
        room.members.iter().all(Option::is_none)
    });
    if empty {
        st.rooms.remove(&code);
        log!("{from}: sale de la sala {code}, que se cierra ({} abiertas)", st.rooms.len());
    } else {
        st.forward_msg(&code, RELAY, ALL, &[b'-', slot]);
        log!("{from}: sale de la sala {code}");
    }
}

/// Los datagramas: la ficha dice de quién es; se reenvían a su destino con quién los manda delante.
fn udp_loop(state: Shared, udp: UdpSocket) {
    let mut buf = [0u8; 2048];
    let mut out = Vec::with_capacity(2048);
    loop {
        let (n, src) = match udp.recv_from(&mut buf) {
            Ok(r) => r,
            // En Windows, un ICMP de «puerto inalcanzable» llega como error en el siguiente recv: se ignora.
            Err(_) => continue,
        };
        if n < 9 {
            continue;
        }
        let token = u64::from_le_bytes(buf[..8].try_into().unwrap());
        let dst = buf[8];
        let mut st = state.lock().unwrap();
        let Some((code, from)) = st.tokens.get(&token).cloned() else { continue };
        let Some(room) = st.rooms.get_mut(&code) else { continue };
        if let Some(Some(m)) = room.members.get_mut(from as usize) {
            if m.token == token {
                m.udp = Some(src);
            }
        }
        if dst == RELAY {
            let _ = udp.send_to(&[RELAY], src);
            continue;
        }
        out.clear();
        out.push(from);
        out.extend_from_slice(&buf[9..n]);
        for (i, slot) in room.members.iter().enumerate() {
            let Some(Member { udp: Some(addr), .. }) = slot else { continue };
            if i as u8 != from && (dst == ALL || dst == i as u8) {
                let _ = udp.send_to(&out, *addr);
            }
        }
    }
}

fn main() {
    let arg = std::env::args().nth(1).unwrap_or_else(|| "7777".into());
    let bind: SocketAddr = match arg.parse::<u16>() {
        Ok(p) => SocketAddr::from(([0, 0, 0, 0], p)),
        Err(_) => arg.parse().unwrap_or_else(|_| {
            eprintln!("uso: moh_relay [puerto | ip:puerto]");
            std::process::exit(2);
        }),
    };
    let listener = TcpListener::bind(bind).unwrap_or_else(|e| {
        eprintln!("no puedo escuchar en {bind} (TCP): {e}");
        std::process::exit(2);
    });
    let udp = UdpSocket::bind(bind).unwrap_or_else(|e| {
        eprintln!("no puedo escuchar en {bind} (UDP): {e}");
        std::process::exit(2);
    });
    let state: Shared = Arc::default();
    {
        let state = state.clone();
        std::thread::spawn(move || udp_loop(state, udp));
    }
    log!("servidor intermedio de moh en {bind} (TCP y UDP), protocolo {VERSION}");
    for conn in listener.incoming() {
        let Ok(tcp) = conn else { continue };
        let Ok(from) = tcp.peer_addr() else { continue };
        let state = state.clone();
        std::thread::spawn(move || client(state, tcp, from));
    }
}
