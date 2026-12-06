//! Jugar en red: la pantalla partida (LEVEL2P) con cada jugador en su PC.
//!
//! Por la red solo van los mandos. Con el reloj del juego (clock.rs) y la misma entrada, el juego hace siempre lo mismo
//! (replay.rs lo comprueba), así que los dos PCs ejecutan la misma partida entera, desde el arranque, si en cada
//! retrazado los dos tienen los mismos mandos: es el *lockstep*. Lo que se pulsa en un retrazado se aplica
//! `MOH_NET_DELAY` retrazados después (4 por defecto, unos 67 ms), para que le dé tiempo a llegar al otro PC; si en un
//! retrazado aún no ha llegado lo del otro, el juego espera.
//!
//! - `MOH_HOST=7777` espera a que alguien se una en ese puerto (TCP y UDP; `MOH_HOST=127.0.0.1:7777`, solo en esa
//!   dirección): este PC es el jugador 1 y lleva los menús.
//!   `MOH_JOIN=ip:7777` se une (jugador 2). Los dos usan su teclado, su mando y su ratón como los del jugador 1 (sus
//!   teclas, no las del 2), y van a su jugador.
//! - El saludo, por TCP: el que se une manda la huella de su `moh.exe` y de su disco, que tienen que ser los mismos; el
//!   anfitrión le manda su `MOH_NET_DELAY`, las variables de entorno que cambian lo que hace el juego (las de
//!   replay.rs) y su tarjeta de memoria, con la que juegan los dos (el que se une, solo en memoria: no la guarda).
//! - Los mandos, por UDP: cada paquete lleva los de este PC que el otro aún no ha confirmado (si se pierde uno, el
//!   siguiente los repite), lo que ha recibido del otro y la huella de la memoria del juego de los últimos retrazados
//!   múltiplos de 8. Si las huellas no coinciden, la partida se ha desincronizado: moh.log dice en qué retrazado.
//! - Al cerrar la ventana se avisa al otro, que también se cierra; si el otro deja de contestar 20 s
//!   (`MOH_NET_TIMEOUT`), el juego se cierra (código 4).
//! - Para probar: `MOH_NET_LAG=ms` retrasa lo que se manda y `MOH_NET_LOSS=n` tira el n % de los paquetes;
//!   `MOH_NET_TEST_DESYNC=n` cambia un byte de la memoria del juego en el retrazado n, solo en ese PC, para ver que la
//!   desincronización se detecta.
//!
//! Con `MOH_RECORD` cada PC graba la partida (la misma en los dos), que luego se repite sin red.

use std::collections::{HashMap, HashSet, VecDeque};
use std::io::{ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpListener, TcpStream, ToSocketAddrs, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::OnceLock;
use std::time::{Duration, Instant};

use crate::mouse::Mouse;

const MAGIC: &[u8; 8] = b"MOHNET\0\0";
/// Versión del protocolo: los dos tienen que hablar la misma.
const PROTO: u32 = 1;
/// Cada cuántos retrazados se compara la huella de la memoria (calcularla cuesta 1-2 ms).
const HASH_EVERY: u32 = 8;
/// Mandos como mucho en un paquete.
const MAX_SEND: usize = 64;
/// Huellas propias que lleva cada paquete.
const SEND_HASHES: usize = 4;
/// Cada cuánto se vuelve a mandar el último paquete mientras se espera al otro.
const RESEND: Duration = Duration::from_millis(15);

const HI: u8 = 1;
const HI_ACK: u8 = 2;
const INPUT: u8 = 3;
const READY: u8 = 4;
const BYE: u8 = 5;
/// Bytes de un mando en el paquete: botones u16, banderas u8 (bit 0: modo ratón), ratón i32 x, i32 y.
const INPUT_SIZE: usize = 11;

#[derive(Clone, Copy, Default)]
struct Input {
    buttons: u16,
    mouse: Mouse,
}

struct Net {
    sock: UdpSocket,
    /// El jugador de este PC: 0 el anfitrión, 1 el que se une.
    player: usize,
    token: u64,
    /// Retrazados que ya han pedido su entrada.
    frame: u32,
    /// Los mandos de este PC y los del otro, por retrazado (los `delay` primeros, sueltos).
    local: Vec<Input>,
    remote: Vec<Input>,
    /// Retrazados de este PC que el otro ya tiene.
    peer_ack: u32,
    /// Huellas de la memoria por retrazado, de aquí y del otro, aún sin comparar; las últimas de aquí, para mandar.
    local_hash: HashMap<u32, u64>,
    remote_hash: HashMap<u32, u64>,
    recent: VecDeque<(u32, u64)>,
    /// Retrazados ya comparados (el otro repite sus huellas en varios paquetes).
    done: HashSet<u32>,
    compared: u32,
    desync: Option<u32>,
    last_recv: Instant,
    last_send: Instant,
    timeout: Duration,
    /// Esperas al otro: cuántas y cuánto en total.
    stalls: u32,
    stall_time: Duration,
    /// Simulación de una red mala.
    lag: Duration,
    loss: u32,
    rng: u64,
    outq: VecDeque<(Instant, Vec<u8>)>,
    test_desync: Option<u32>,
    /// El otro ya ha arrancado el juego (ha dicho que está listo o ya manda mandos).
    peer_ready: bool,
}

static mut NET: Option<Net> = None;
static CARD: OnceLock<Vec<u8>> = OnceLock::new();
static WAITING: AtomicBool = AtomicBool::new(false);

fn net() -> Option<&'static mut Net> {
    unsafe { (*std::ptr::addr_of_mut!(NET)).as_mut() }
}

/// Se juega en red.
pub fn active() -> bool {
    net().is_some()
}

/// El jugador de este PC (0 si no se juega en red).
pub fn local_player() -> usize {
    net().map_or(0, |n| n.player)
}

/// La tarjeta del anfitrión, en el PC que se une (None en el anfitrión o sin red).
pub fn card() -> Option<Vec<u8>> {
    CARD.get().cloned()
}

/// Se está esperando al otro PC (el vigilante de crash.rs no lo toma por un cuelgue).
pub fn waiting() -> bool {
    WAITING.load(Ordering::Relaxed)
}

fn env_num<T: std::str::FromStr>(name: &str, default: T) -> T {
    std::env::var(name).ok().and_then(|v| v.trim().parse().ok()).unwrap_or(default)
}

fn fail(msg: &str) -> ! {
    crate::log!("red: {msg}");
    std::process::exit(2);
}

// --- El saludo (TCP): mensajes con su longitud (u32) delante.

fn write_msg(s: &mut TcpStream, body: &[u8]) -> std::io::Result<()> {
    s.write_all(&(body.len() as u32).to_le_bytes())?;
    s.write_all(body)
}

fn read_msg(s: &mut TcpStream) -> std::io::Result<Vec<u8>> {
    let mut n = [0u8; 4];
    s.read_exact(&mut n)?;
    let n = u32::from_le_bytes(n) as usize;
    if n > 1 << 20 {
        return Err(std::io::Error::new(ErrorKind::InvalidData, "mensaje demasiado grande"));
    }
    let mut b = vec![0u8; n];
    s.read_exact(&mut b)?;
    Ok(b)
}

/// Lector de un mensaje.
struct Cur<'a>(&'a [u8]);

impl Cur<'_> {
    fn take(&mut self, n: usize) -> Option<&[u8]> {
        if self.0.len() < n {
            return None;
        }
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        Some(a)
    }
    fn u8(&mut self) -> Option<u8> {
        Some(self.take(1)?[0])
    }
    fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes(self.take(2)?.try_into().ok()?))
    }
    fn u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    fn i32(&mut self) -> Option<i32> {
        Some(i32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    fn u64(&mut self) -> Option<u64> {
        Some(u64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }
    fn str(&mut self) -> Option<String> {
        let n = self.u16()? as usize;
        Some(String::from_utf8_lossy(self.take(n)?).into_owned())
    }
}

fn put_str(out: &mut Vec<u8>, s: &str) {
    out.extend_from_slice(&(s.len() as u16).to_le_bytes());
    out.extend_from_slice(s.as_bytes());
}

/// Lo que comprueba el saludo: la huella del juego y la del disco.
fn fingerprints() -> (u64, u64) {
    (crate::replay::exe_hash(), crate::psx::cd::fingerprint())
}

/// Se llama al arrancar, antes que replay::init (el que se une recibe aquí el entorno del anfitrión). Sin MOH_HOST ni
/// MOH_JOIN no hace nada.
pub fn init() {
    let host = std::env::var("MOH_HOST").ok().filter(|v| !v.is_empty());
    let join = std::env::var("MOH_JOIN").ok().filter(|v| !v.is_empty());
    if host.is_none() && join.is_none() {
        return;
    }
    if std::env::var_os("MOH_REPLAY").is_some() {
        fail("MOH_REPLAY no se puede usar en red");
    }
    let (sock, player, delay, token) = match (host, join) {
        (Some(v), None) => {
            // «7777» escucha en todas las direcciones; «127.0.0.1:7777», solo en esa.
            let bind: SocketAddr = match v.trim().parse::<u16>() {
                Ok(port) => SocketAddr::from(([0, 0, 0, 0], port)),
                Err(_) => v.trim().parse().unwrap_or_else(|_| fail(&format!("MOH_HOST: «{v}» no es un puerto ni ip:puerto"))),
            };
            let (s, d, t) = host_handshake(bind);
            (s, 0, d, t)
        }
        (None, Some(addr)) => {
            let (s, d, t) = join_handshake(&addr);
            (s, 1, d, t)
        }
        _ => fail("MOH_HOST y MOH_JOIN a la vez"),
    };
    sock.set_nonblocking(true).unwrap_or_else(|e| fail(&format!("UDP: {e}")));
    let now = Instant::now();
    let lag = Duration::from_millis(env_num("MOH_NET_LAG", 0));
    let loss = env_num("MOH_NET_LOSS", 0u32).min(100);
    crate::log!("red: conectados; jugador {}, retardo {delay} retrazados", player + 1);
    if !lag.is_zero() || loss > 0 {
        crate::log!("red: simulando {} ms de retardo y {loss} % de paquetes perdidos al mandar", lag.as_millis());
    }
    unsafe {
        NET = Some(Net {
            sock,
            player,
            token,
            frame: 0,
            local: vec![Input::default(); delay as usize],
            remote: vec![Input::default(); delay as usize],
            peer_ack: delay,
            local_hash: HashMap::new(),
            remote_hash: HashMap::new(),
            recent: VecDeque::new(),
            done: HashSet::new(),
            compared: 0,
            desync: None,
            last_recv: now,
            last_send: now,
            timeout: Duration::from_secs(env_num("MOH_NET_TIMEOUT", 20)),
            stalls: 0,
            stall_time: Duration::ZERO,
            lag,
            loss,
            rng: token | 1,
            outq: VecDeque::new(),
            test_desync: std::env::var("MOH_NET_TEST_DESYNC").ok().and_then(|v| v.parse().ok()),
            peer_ready: false,
        });
    }
}

fn host_handshake(bind: SocketAddr) -> (UdpSocket, u32, u64) {
    let port = bind.port();
    let listener = TcpListener::bind(bind).unwrap_or_else(|e| fail(&format!("no puedo escuchar en {bind} (TCP): {e}")));
    let udp = UdpSocket::bind(bind).unwrap_or_else(|e| fail(&format!("no puedo escuchar en {bind} (UDP): {e}")));
    let delay: u32 = env_num("MOH_NET_DELAY", 4u32).clamp(1, 30);
    let (exe, disc) = fingerprints();
    crate::log!("red: esperando al otro jugador en el puerto {port}");
    loop {
        let Ok((mut tcp, from)) = listener.accept() else { continue };
        let _ = tcp.set_read_timeout(Some(Duration::from_secs(10)));
        let _ = tcp.set_nodelay(true);
        crate::log!("red: se conecta {from}");
        let hello = match read_msg(&mut tcp) {
            Ok(h) => h,
            Err(e) => {
                crate::log!("red: {from} no saluda: {e}");
                continue;
            }
        };
        let mut c = Cur(&hello);
        let check = (|| {
            if c.take(8)? != MAGIC {
                return Some(Err("no es un moh".to_string()));
            }
            let proto = c.u32()?;
            let (their_exe, their_disc) = (c.u64()?, c.u64()?);
            Some(if proto != PROTO {
                Err(format!("protocolo {proto}, aquí {PROTO}"))
            } else if their_exe != exe {
                Err("otro moh.exe (los dos tienen que tener el mismo)".to_string())
            } else if their_disc != disc {
                Err("otra imagen del disco".to_string())
            } else {
                Ok(())
            })
        })()
        .unwrap_or_else(|| Err("saludo incompleto".to_string()));
        if let Err(why) = check {
            crate::log!("red: rechazo a {from}: {why}");
            let mut r = vec![b'R'];
            r.extend_from_slice(why.as_bytes());
            let _ = write_msg(&mut tcp, &r);
            continue;
        }
        let token = Instant::now().elapsed().as_nanos() as u64
            ^ std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_nanos() as u64);
        let mut w = vec![b'W'];
        w.extend_from_slice(&delay.to_le_bytes());
        w.extend_from_slice(&token.to_le_bytes());
        let env: Vec<(&str, String)> =
            crate::replay::ENV.iter().filter_map(|k| Some((*k, std::env::var(k).ok()?))).collect();
        w.extend_from_slice(&(env.len() as u32).to_le_bytes());
        for (k, v) in &env {
            put_str(&mut w, k);
            put_str(&mut w, v);
        }
        let card = crate::psx::card::image();
        w.extend_from_slice(&(card.len() as u32).to_le_bytes());
        w.extend_from_slice(&card);
        if let Err(e) = write_msg(&mut tcp, &w) {
            crate::log!("red: no puedo contestar a {from}: {e}");
            continue;
        }
        // El primer paquete UDP del otro dice desde dónde manda (puede ir por un router).
        let _ = udp.set_read_timeout(Some(Duration::from_millis(200)));
        let t0 = Instant::now();
        let mut buf = [0u8; 64];
        while t0.elapsed() < Duration::from_secs(10) {
            match udp.recv_from(&mut buf) {
                Ok((9, src)) if buf[0] == HI && buf[1..9] == token.to_le_bytes() && src.ip() == from.ip() => {
                    if udp.connect(src).is_err() {
                        break;
                    }
                    let mut ack = vec![HI_ACK];
                    ack.extend_from_slice(&token.to_le_bytes());
                    let _ = udp.send(&ack);
                    crate::log!("red: {src} (UDP) es el jugador 2");
                    return (udp, delay, token);
                }
                _ => {}
            }
        }
        crate::log!("red: {from} no ha llegado por UDP (¿cortafuegos?); espero a otro");
    }
}

fn join_handshake(addr: &str) -> (UdpSocket, u32, u64) {
    let Some(sa): Option<SocketAddr> = addr.to_socket_addrs().ok().and_then(|mut a| a.next()) else {
        fail(&format!("MOH_JOIN: no entiendo «{addr}» (ip:puerto)"))
    };
    crate::log!("red: conectando con {sa}");
    let t0 = Instant::now();
    let mut tcp = loop {
        match TcpStream::connect_timeout(&sa, Duration::from_secs(2)) {
            Ok(s) => break s,
            Err(e) if t0.elapsed() > Duration::from_secs(60) => fail(&format!("no puedo conectar con {sa}: {e}")),
            Err(_) => std::thread::sleep(Duration::from_millis(500)),
        }
    };
    let _ = tcp.set_read_timeout(Some(Duration::from_secs(30)));
    let _ = tcp.set_nodelay(true);
    let (exe, disc) = fingerprints();
    let mut hello = MAGIC.to_vec();
    hello.extend_from_slice(&PROTO.to_le_bytes());
    hello.extend_from_slice(&exe.to_le_bytes());
    hello.extend_from_slice(&disc.to_le_bytes());
    if let Err(e) = write_msg(&mut tcp, &hello) {
        fail(&format!("no puedo saludar a {sa}: {e}"));
    }
    let reply = read_msg(&mut tcp).unwrap_or_else(|e| fail(&format!("{sa} no contesta: {e}")));
    if reply.first() == Some(&b'R') {
        fail(&format!("{sa} no me deja entrar: {}", String::from_utf8_lossy(&reply[1..])));
    }
    let mut c = Cur(&reply);
    let parsed = (|| {
        if c.u8()? != b'W' {
            return None;
        }
        let delay = c.u32()?;
        let token = c.u64()?;
        let mut env = Vec::new();
        for _ in 0..c.u32()? {
            let k = c.str()?;
            env.push((k, c.str()?));
        }
        let n = c.u32()? as usize;
        Some((delay, token, env, c.take(n)?.to_vec()))
    })();
    let Some((delay, token, env, card)) = parsed else { fail(&format!("{sa}: respuesta que no entiendo")) };
    // El entorno del anfitrión: lo que cambia lo que hace el juego tiene que ser igual en los dos.
    for k in crate::replay::ENV {
        std::env::remove_var(k);
    }
    for (k, v) in &env {
        std::env::set_var(k, v);
    }
    crate::log!("red: entorno del anfitrión {env:?}; su tarjeta, solo en memoria");
    let _ = CARD.set(card);
    let udp = UdpSocket::bind(("0.0.0.0", 0)).unwrap_or_else(|e| fail(&format!("UDP: {e}")));
    udp.connect(sa).unwrap_or_else(|e| fail(&format!("UDP con {sa}: {e}")));
    let _ = udp.set_read_timeout(Some(Duration::from_millis(100)));
    let mut hi = vec![HI];
    hi.extend_from_slice(&token.to_le_bytes());
    let t0 = Instant::now();
    let mut buf = [0u8; 64];
    while t0.elapsed() < Duration::from_secs(10) {
        let _ = udp.send(&hi);
        if let Ok(9) = udp.recv(&mut buf) {
            if buf[0] == HI_ACK && buf[1..9] == token.to_le_bytes() {
                return (udp, delay, token);
            }
        }
    }
    fail(&format!("{sa} no contesta por UDP (¿cortafuegos, o el puerto UDP sin abrir en su router?)"))
}

impl Net {
    fn rand(&mut self) -> u32 {
        self.rng ^= self.rng << 13;
        self.rng ^= self.rng >> 7;
        self.rng ^= self.rng << 17;
        (self.rng >> 32) as u32
    }

    fn send_raw(&mut self, pkt: Vec<u8>) {
        if self.loss > 0 && self.rand() % 100 < self.loss {
            return;
        }
        if self.lag.is_zero() {
            let _ = self.sock.send(&pkt);
        } else {
            self.outq.push_back((Instant::now() + self.lag, pkt));
        }
    }

    /// Manda los mandos que el otro no tiene, lo que se tiene del otro y las últimas huellas.
    fn send(&mut self) {
        let first = self.peer_ack.min(self.local.len() as u32);
        let count = (self.local.len() - first as usize).min(MAX_SEND);
        let mut p = Vec::with_capacity(16 + count * INPUT_SIZE + SEND_HASHES * 12);
        p.push(INPUT);
        p.extend_from_slice(&(self.remote.len() as u32).to_le_bytes());
        p.extend_from_slice(&first.to_le_bytes());
        p.push(count as u8);
        for i in &self.local[first as usize..first as usize + count] {
            p.extend_from_slice(&i.buttons.to_le_bytes());
            p.push(i.mouse.on as u8);
            p.extend_from_slice(&i.mouse.dx.to_le_bytes());
            p.extend_from_slice(&i.mouse.dy.to_le_bytes());
        }
        p.push(self.recent.len() as u8);
        for (f, h) in &self.recent {
            p.extend_from_slice(&f.to_le_bytes());
            p.extend_from_slice(&h.to_le_bytes());
        }
        self.send_raw(p);
        self.last_send = Instant::now();
    }

    /// Manda lo que la simulación de retardo tenía guardado y lee todo lo que ha llegado.
    fn poll(&mut self) {
        let now = Instant::now();
        while self.outq.front().is_some_and(|(t, _)| *t <= now) {
            let (_, p) = self.outq.pop_front().unwrap();
            let _ = self.sock.send(&p);
        }
        let mut buf = [0u8; 2048];
        loop {
            match self.sock.recv(&mut buf) {
                Ok(n) => {
                    let p = buf[..n].to_vec();
                    self.on_packet(&p);
                }
                // En Windows, un ICMP de «puerto inalcanzable» llega como error en el siguiente recv: se ignora.
                Err(e) if e.kind() == ErrorKind::WouldBlock => break,
                Err(_) => continue,
            }
        }
    }

    fn on_packet(&mut self, p: &[u8]) {
        let mut c = Cur(p);
        match c.u8() {
            Some(HI) => {
                // El otro no ha recibido la respuesta al saludo.
                let mut ack = vec![HI_ACK];
                ack.extend_from_slice(&self.token.to_le_bytes());
                let _ = self.sock.send(&ack);
                self.last_recv = Instant::now();
            }
            Some(BYE) => {
                crate::log!("red: el otro jugador ha salido");
                std::process::exit(0);
            }
            Some(READY) => {
                self.peer_ready = true;
                self.last_recv = Instant::now();
            }
            Some(INPUT) => {
                self.peer_ready = true;
                let ok = (|| {
                    let ack = c.u32()?;
                    let first = c.u32()?;
                    let count = c.u8()? as u32;
                    let mut inputs = Vec::with_capacity(count as usize);
                    for _ in 0..count {
                        let buttons = c.u16()?;
                        let on = c.u8()? & 1 != 0;
                        inputs.push(Input { buttons, mouse: Mouse { on, dx: c.i32()?, dy: c.i32()? } });
                    }
                    let mut hashes = Vec::new();
                    for _ in 0..c.u8()? {
                        hashes.push((c.u32()?, c.u64()?));
                    }
                    self.peer_ack = self.peer_ack.max(ack.min(self.local.len() as u32));
                    for (i, input) in inputs.into_iter().enumerate() {
                        if first + i as u32 == self.remote.len() as u32 {
                            self.remote.push(input);
                        }
                    }
                    for (f, h) in hashes {
                        if f + 600 > self.frame && !self.done.contains(&f) {
                            self.remote_hash.insert(f, h);
                            self.compare(f);
                        }
                    }
                    Some(())
                })();
                if ok.is_some() {
                    self.last_recv = Instant::now();
                }
            }
            _ => {}
        }
    }

    /// Compara la huella del retrazado `f` si ya están las dos.
    fn compare(&mut self, f: u32) {
        let (Some(&a), Some(&b)) = (self.local_hash.get(&f), self.remote_hash.get(&f)) else { return };
        self.local_hash.remove(&f);
        self.remote_hash.remove(&f);
        self.done.insert(f);
        if a == b {
            self.compared += 1;
        } else if self.desync.is_none() {
            self.desync = Some(f);
            crate::log!(
                "red: DESINCRONIZADA en el retrazado {f} (huella {a:016x} aquí, {b:016x} allí): los dos PCs ya no juegan \
                 la misma partida. Para buscar la causa, grabad los dos con MOH_RECORD y repetid cada grabación."
            );
        }
    }
}

/// Al salir: avisa al otro (varias veces, por si se pierde alguno).
pub fn bye() {
    let Some(s) = net() else { return };
    for _ in 0..3 {
        let _ = s.sock.send(&[BYE]);
    }
}

/// Justo antes de arrancar el juego, con la ventana, la GPU y el sonido ya listos: espera a que el otro también lo
/// esté, para que los dos empiecen a la vez (cada PC tarda lo suyo en abrir la ventana).
pub fn start() {
    let Some(s) = net() else { return };
    let t0 = Instant::now();
    WAITING.store(true, Ordering::Relaxed);
    while !s.peer_ready {
        if s.last_send.elapsed() >= RESEND {
            s.send_raw(vec![READY]);
            s.last_send = Instant::now();
        }
        std::thread::sleep(Duration::from_millis(1));
        s.poll();
        if s.last_recv.elapsed() >= s.timeout {
            crate::log!("red: el otro jugador no arranca; se acaba");
            std::process::exit(4);
        }
    }
    // Por si el otro aún no ha oído el nuestro: lo oirá o verá llegar los mandos.
    s.send_raw(vec![READY]);
    WAITING.store(false, Ordering::Relaxed);
    crate::log!("red: los dos listos ({} ms esperando al otro)", t0.elapsed().as_millis());
}

/// Al principio de cada retrazado (`n`: los que ya han pasado), después de replay::on_vsync.
pub fn on_vsync(n: u32) {
    let Some(s) = net() else { return };
    if s.test_desync == Some(n) {
        // El último byte de la RAM del juego (el final del montón, que no se usa).
        let ram = crate::overlay::ram();
        unsafe { *(ram.as_ptr().add(ram.len() - 1) as *mut u8) ^= 0x5A };
        crate::log!("red: MOH_NET_TEST_DESYNC: cambiado un byte de la memoria en el retrazado {n}");
    }
    if n % HASH_EVERY != 0 {
        return;
    }
    let h = crate::replay::frame_hash();
    s.local_hash.insert(n, h);
    s.recent.push_back((n, h));
    if s.recent.len() > SEND_HASHES {
        s.recent.pop_front();
    }
    s.compare(n);
    // Lo ya comparado o demasiado viejo se olvida.
    let old = n.saturating_sub(600);
    s.local_hash.retain(|&f, _| f >= old);
    s.remote_hash.retain(|&f, _| f >= old);
    s.done.retain(|&f| f >= old);
    if n > 0 && n % 1200 == 0 {
        crate::log!(
            "red: retrazado {n}: {} esperas al otro ({} ms en total), {} huellas iguales{}",
            s.stalls,
            s.stall_time.as_millis(),
            s.compared,
            if s.desync.is_some() { ", DESINCRONIZADA" } else { "" }
        );
    }
}

/// La entrada de este retrazado en red: `buttons` y `mouse` son los de este PC (en los 16 bits del puerto 1); devuelve
/// los dos puertos y el ratón de cada jugador, iguales en los dos PCs. Si aún no ha llegado lo del otro, espera
/// (atendiendo la ventana con `pump`, que dice si sigue abierta).
pub fn input(buttons: u16, mouse: Mouse, pump: &mut dyn FnMut() -> bool) -> (u32, [Mouse; 2]) {
    let s = net().expect("net::input sin red");
    let n = s.frame as usize;
    s.frame += 1;
    s.local.push(Input { buttons, mouse });
    s.poll();
    s.send();
    if s.remote.len() <= n {
        WAITING.store(true, Ordering::Relaxed);
        let t0 = Instant::now();
        let mut last_pump = t0;
        let mut said = Duration::ZERO;
        while s.remote.len() <= n {
            std::thread::sleep(Duration::from_millis(1));
            s.poll();
            if s.last_send.elapsed() >= RESEND {
                s.send();
            }
            if last_pump.elapsed() >= Duration::from_millis(16) {
                last_pump = Instant::now();
                if !pump() {
                    crate::log!("ventana cerrada");
                    bye();
                    std::process::exit(0);
                }
            }
            let waited = t0.elapsed();
            if waited >= said + Duration::from_secs(2) {
                said = waited;
                crate::log!("red: esperando al otro jugador ({} s, retrazado {n})", waited.as_secs());
            }
            if s.last_recv.elapsed() >= s.timeout {
                crate::log!("red: el otro jugador no contesta desde hace {} s; se acaba", s.timeout.as_secs());
                std::process::exit(4);
            }
        }
        s.stalls += 1;
        s.stall_time += t0.elapsed();
        if t0.elapsed() >= Duration::from_millis(100) {
            crate::log!("red: {} ms esperando al otro en el retrazado {n}", t0.elapsed().as_millis());
        }
        // El que espera iba por delante: se queda al paso del otro.
        crate::clock::forgive(t0.elapsed());
        WAITING.store(false, Ordering::Relaxed);
    }
    let (me, other) = (s.local[n], s.remote[n]);
    let (p1, p2) = if s.player == 0 { (me, other) } else { (other, me) };
    (p1.buttons as u32 | (p2.buttons as u32) << 16, [p1.mouse, p2.mouse])
}
