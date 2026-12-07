//! El servidor de partidas: salas con código, la lista de las públicas y el reenvío entre los jugadores de cada sala
//! (proto.rs). Lo usan el programa sin ventana (main.rs) y la ventana del servidor (crates/moh_server).

use std::collections::HashMap;
use std::io::{self, Write};
use std::net::{Shutdown, SocketAddr, TcpListener, TcpStream, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use crate::proto::{self, Ask, RoomInfo, ALL, RELAY};

/// Letras de los códigos (sin I ni O, que se confunden con 1 y 0).
const CODE_CHARS: &[u8] = b"ABCDEFGHJKLMNPQRSTUVWXYZ";
/// Salas como mucho a la vez.
const MAX_ROOMS: usize = 1000;

pub type Logger = Arc<dyn Fn(&str) + Send + Sync>;

pub struct Config {
    pub bind: SocketAddr,
    /// El nombre que ven los jugadores en la lista.
    pub name: String,
    pub log: Logger,
}

struct Member {
    /// Para escribirle (la lectura va en su hilo).
    tcp: TcpStream,
    /// Desde dónde manda por UDP (lo dice su primer datagrama).
    udp: Option<SocketAddr>,
    token: u64,
}

struct Room {
    name: String,
    public: bool,
    members: Vec<Option<Member>>,
    created: Instant,
}

impl Room {
    fn players(&self) -> u8 {
        self.members.iter().filter(|m| m.is_some()).count() as u8
    }
}

/// Una sala, para enseñarla en la ventana del servidor (también las que no salen en la lista).
#[derive(Clone, Debug)]
pub struct RoomStatus {
    pub info: RoomInfo,
    pub public: bool,
    pub age: Duration,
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

    /// Las salas que salen en la lista: públicas y con sitio.
    fn listed(&self) -> Vec<RoomInfo> {
        let mut v: Vec<(&Instant, RoomInfo)> = self
            .rooms
            .iter()
            .filter(|(_, r)| r.public && r.players() < r.members.len() as u8)
            .map(|(code, r)| {
                (
                    &r.created,
                    RoomInfo { code: code.clone(), name: r.name.clone(), players: r.players(), max: r.members.len() as u8 },
                )
            })
            .collect();
        v.sort_by_key(|(t, _)| **t);
        v.into_iter().map(|(_, r)| r).take(200).collect()
    }
}

struct Shared {
    state: Mutex<State>,
    stop: AtomicBool,
    name: String,
    log: Logger,
}

impl Shared {
    fn log(&self, msg: &str) {
        (self.log)(msg);
    }
}

pub struct Server {
    shared: Arc<Shared>,
    pub addr: SocketAddr,
}

impl Server {
    /// Escucha en `cfg.bind` (TCP y UDP) y atiende en otros hilos hasta `stop` (o hasta soltarlo).
    pub fn start(cfg: Config) -> io::Result<Server> {
        let listener = TcpListener::bind(cfg.bind)?;
        let udp = UdpSocket::bind(cfg.bind)?;
        let addr = listener.local_addr()?;
        listener.set_nonblocking(true)?;
        udp.set_read_timeout(Some(Duration::from_millis(200)))?;
        let shared = Arc::new(Shared {
            state: Mutex::default(),
            stop: AtomicBool::new(false),
            name: proto::clean_name(&cfg.name),
            log: cfg.log,
        });
        {
            let shared = shared.clone();
            std::thread::spawn(move || udp_loop(&shared, udp));
        }
        {
            let shared = shared.clone();
            std::thread::spawn(move || {
                while !shared.stop.load(Ordering::Relaxed) {
                    match listener.accept() {
                        Ok((tcp, from)) => {
                            let _ = tcp.set_nonblocking(false);
                            let shared = shared.clone();
                            std::thread::spawn(move || client(&shared, tcp, from));
                        }
                        Err(_) => std::thread::sleep(Duration::from_millis(50)),
                    }
                }
            });
        }
        shared.log(&format!(
            "servidor «{}» en {addr} (TCP y UDP), protocolo {}",
            shared.name,
            proto::VERSION
        ));
        Ok(Server { shared, addr })
    }

    /// Todas las salas, de la más vieja a la más nueva.
    pub fn rooms(&self) -> Vec<RoomStatus> {
        let st = self.shared.state.lock().unwrap();
        let mut v: Vec<RoomStatus> = st
            .rooms
            .iter()
            .map(|(code, r)| RoomStatus {
                info: RoomInfo {
                    code: code.clone(),
                    name: r.name.clone(),
                    players: r.players(),
                    max: r.members.len() as u8,
                },
                public: r.public,
                age: r.created.elapsed(),
            })
            .collect();
        v.sort_by(|a, b| b.age.cmp(&a.age));
        v
    }

    /// Deja de escuchar y echa a todos.
    pub fn stop(&self) {
        if self.shared.stop.swap(true, Ordering::Relaxed) {
            return;
        }
        let mut st = self.shared.state.lock().unwrap();
        for room in st.rooms.values_mut() {
            for m in room.members.iter_mut().flatten() {
                let _ = m.tcp.shutdown(Shutdown::Both);
            }
        }
        st.rooms.clear();
        st.tokens.clear();
        drop(st);
        self.shared.log("servidor apagado");
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        self.stop();
    }
}

fn client(shared: &Shared, mut tcp: TcpStream, from: SocketAddr) {
    let _ = tcp.set_nodelay(true);
    let _ = tcp.set_read_timeout(Some(Duration::from_secs(10)));
    let _ = tcp.set_write_timeout(Some(Duration::from_secs(5)));
    let refuse = |tcp: &mut TcpStream, why: &str| {
        shared.log(&format!("{from}: {why}"));
        let _ = proto::write_msg(tcp, &proto::encode_err(why));
    };
    let ask = match proto::read_msg(&mut tcp).map_err(|e| e.to_string()).and_then(|m| Ask::decode(&m)) {
        Ok(a) => a,
        Err(why) => return refuse(&mut tcp, &why),
    };
    if shared.stop.load(Ordering::Relaxed) {
        return;
    }
    if ask == Ask::List {
        let list = shared.state.lock().unwrap().listed();
        let _ = proto::write_msg(&mut tcp, &proto::encode_list(&shared.name, &list));
        return;
    }
    let Ok(writer) = tcp.try_clone() else { return };
    // Entrar en la sala.
    let joined = {
        let mut st = shared.state.lock().unwrap();
        let token = st.rand();
        let place = match ask {
            Ask::Create { max, name, public } => {
                if st.rooms.len() >= MAX_ROOMS {
                    Err("el servidor está lleno".to_string())
                } else {
                    let code = st.new_code();
                    let name = if name.is_empty() { format!("Sala {code}") } else { name };
                    let mut members: Vec<Option<Member>> = (0..max).map(|_| None).collect();
                    members[0] = Some(Member { tcp: writer, udp: None, token });
                    shared.log(&format!(
                        "{from}: crea la sala {code} «{name}» (hasta {max}{})",
                        if public { "" } else { ", privada" }
                    ));
                    st.rooms.insert(code.clone(), Room { name, public, members, created: Instant::now() });
                    Ok((code, 0u8))
                }
            }
            Ask::Join(code) => match st.rooms.get_mut(&code) {
                None => Err(format!("no hay ninguna sala {code}")),
                Some(room) => match room.members.iter().position(Option::is_none) {
                    None => Err(format!("la sala {code} está llena")),
                    Some(i) => {
                        room.members[i] = Some(Member { tcp: writer, udp: None, token });
                        shared.log(&format!("{from}: entra en la sala {code} (puesto {i})"));
                        Ok((code, i as u8))
                    }
                },
            },
            Ask::List => unreachable!(),
        };
        match place {
            Ok((code, slot)) => {
                st.tokens.insert(token, (code.clone(), slot));
                if proto::write_msg(&mut tcp, &proto::encode_ok(slot, &code, token)).is_ok() {
                    st.forward_msg(&code, RELAY, ALL, &[b'+', slot]);
                }
                Ok((code, slot, token))
            }
            Err(why) => Err(why),
        }
    };
    let (code, slot, token) = match joined {
        Ok(j) => j,
        Err(why) => return refuse(&mut tcp, &why),
    };
    // Lo que mande, a quien diga; hasta que se vaya.
    let _ = tcp.set_read_timeout(None);
    while let Ok(m) = proto::read_msg(&mut tcp) {
        if let Some((&dst, body)) = m.split_first() {
            shared.state.lock().unwrap().forward_msg(&code, slot, dst, body);
        }
    }
    let mut st = shared.state.lock().unwrap();
    st.tokens.remove(&token);
    // La sala puede no estar ya (servidor apagado) o ser otra con el mismo código: solo si el puesto sigue siendo suyo.
    let Some(room) = st.rooms.get_mut(&code) else { return };
    if !matches!(&room.members[slot as usize], Some(m) if m.token == token) {
        return;
    }
    room.members[slot as usize] = None;
    if room.players() == 0 {
        st.rooms.remove(&code);
        shared.log(&format!("{from}: sale de la sala {code}, que se cierra ({} abiertas)", st.rooms.len()));
    } else {
        st.forward_msg(&code, RELAY, ALL, &[b'-', slot]);
        shared.log(&format!("{from}: sale de la sala {code}"));
    }
}

/// Los datagramas: la ficha dice de quién es; se reenvían a su destino con quién los manda delante.
fn udp_loop(shared: &Shared, udp: UdpSocket) {
    let mut buf = [0u8; 2048];
    let mut out = Vec::with_capacity(2048);
    while !shared.stop.load(Ordering::Relaxed) {
        let (n, src) = match udp.recv_from(&mut buf) {
            Ok(r) => r,
            // Sin nada (cada 200 ms, para ver si hay que parar) o, en Windows, un ICMP de «puerto inalcanzable».
            Err(_) => continue,
        };
        if n < 9 {
            continue;
        }
        let token = u64::from_le_bytes(buf[..8].try_into().unwrap());
        let dst = buf[8];
        let mut st = shared.state.lock().unwrap();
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
