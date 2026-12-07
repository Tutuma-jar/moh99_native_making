//! El transporte de la red (net.rs), detrás de un trait para poder cambiarlo: ahora UDP y TCP, directos o por el
//! servidor de partidas (crates/moh_relay); más adelante WebSocket o WebRTC en el navegador.
//!
//! Un `Link` da dos canales con el otro PC:
//! - datagramas (los mandos y las huellas): sin esperar, pueden perderse o llegar desordenados;
//! - mensajes (el saludo y la sala de espera): llegan todos y en orden; si el otro se va, dan error.
//!
//! **El servidor de partidas** (`MOH_RELAY=ip:puerto`, crates/moh_relay): los dos PCs se conectan a él, que reenvía lo
//! de uno al otro. Ninguno tiene que abrir puertos en su router, y el que se une no necesita la IP del otro: el
//! anfitrión crea una sala (con nombre, y en la lista del servidor si es pública) y el servidor le da un código, con el
//! que se une el otro. El protocolo está en `moh_relay::proto`.

use std::io::{self, ErrorKind, Read, Write};
use std::net::{SocketAddr, TcpStream, UdpSocket};
use std::time::{Duration, Instant};

pub use moh_relay::proto::{read_msg, write_msg};
use moh_relay::proto::{self, Ask, ALL, RELAY};

pub trait Link: Send {
    /// Manda un datagrama (sin esperar; si no cabe, se pierde).
    fn send(&mut self, p: &[u8]);
    /// Un datagrama que haya llegado, sin esperar.
    fn recv(&mut self, buf: &mut [u8]) -> Option<usize>;
    /// Manda un mensaje. Error: el otro se ha ido.
    fn send_msg(&mut self, m: &[u8]) -> io::Result<()>;
    /// Un mensaje que haya llegado, sin esperar. Error: el otro se ha ido (`NotConnected`: el otro ha salido, pero el
    /// servidor sigue).
    fn poll_msg(&mut self) -> io::Result<Option<Vec<u8>>>;
    /// Las direcciones del jugador 1 y del 2, para enseñarlas (o lo que haya en su lugar).
    fn ips(&self) -> [String; 2];

    /// Espera un mensaje, como mucho `t`.
    fn wait_msg(&mut self, t: Duration) -> io::Result<Vec<u8>> {
        let t0 = Instant::now();
        loop {
            if let Some(m) = self.poll_msg()? {
                return Ok(m);
            }
            if t0.elapsed() >= t {
                return Err(io::Error::new(ErrorKind::TimedOut, "no contesta"));
            }
            std::thread::sleep(Duration::from_millis(1));
        }
    }
}

/// Una conexión TCP que no espera, con lo que ha llegado y aún no forma un mensaje entero.
struct Stream {
    tcp: TcpStream,
    buf: Vec<u8>,
}

impl Stream {
    fn new(tcp: TcpStream) -> Stream {
        let _ = tcp.set_nonblocking(true);
        let _ = tcp.set_nodelay(true);
        Stream { tcp, buf: Vec::new() }
    }

    fn send(&mut self, parts: &[&[u8]]) -> io::Result<()> {
        let len: usize = parts.iter().map(|p| p.len()).sum();
        let mut m = Vec::with_capacity(4 + len);
        m.extend_from_slice(&(len as u32).to_le_bytes());
        for p in parts {
            m.extend_from_slice(p);
        }
        // No espera: lo que no quepa ahora se reintenta (son pocos bytes).
        let mut rest = &m[..];
        let t0 = Instant::now();
        while !rest.is_empty() {
            match self.tcp.write(rest) {
                Ok(0) => return Err(ErrorKind::WriteZero.into()),
                Ok(k) => rest = &rest[k..],
                Err(e) if e.kind() == ErrorKind::WouldBlock && t0.elapsed() < Duration::from_secs(5) => {
                    std::thread::sleep(Duration::from_millis(1))
                }
                Err(e) if e.kind() == ErrorKind::Interrupted => {}
                Err(e) => return Err(e),
            }
        }
        Ok(())
    }

    fn poll(&mut self) -> io::Result<Option<Vec<u8>>> {
        if let Some(m) = self.take() {
            return Ok(Some(m));
        }
        let mut b = [0u8; 4096];
        loop {
            match self.tcp.read(&mut b) {
                Ok(0) => return Err(ErrorKind::ConnectionAborted.into()),
                Ok(k) => self.buf.extend_from_slice(&b[..k]),
                Err(e) if e.kind() == ErrorKind::WouldBlock => break,
                Err(e) if e.kind() == ErrorKind::Interrupted => {}
                Err(e) => return Err(e),
            }
        }
        Ok(self.take())
    }

    fn take(&mut self) -> Option<Vec<u8>> {
        if self.buf.len() < 4 {
            return None;
        }
        let len = u32::from_le_bytes(self.buf[..4].try_into().unwrap()) as usize;
        if self.buf.len() < 4 + len {
            return None;
        }
        let m = self.buf[4..4 + len].to_vec();
        self.buf.drain(..4 + len);
        Some(m)
    }
}

fn udp_recv(sock: &UdpSocket, buf: &mut [u8]) -> Option<usize> {
    loop {
        match sock.recv(buf) {
            Ok(n) => return Some(n),
            // En Windows, un ICMP de «puerto inalcanzable» llega como error en el siguiente recv: se ignora.
            Err(e) if e.kind() == ErrorKind::WouldBlock => return None,
            Err(_) => continue,
        }
    }
}

/// Directo: TCP para los mensajes y UDP (ya conectado al otro) para los datagramas.
pub struct Direct {
    udp: UdpSocket,
    tcp: Stream,
    ips: [String; 2],
}

impl Direct {
    /// `player`: el jugador de este PC (0, el anfitrión).
    pub fn new(udp: UdpSocket, tcp: TcpStream, player: usize) -> Direct {
        let ip = |a: io::Result<SocketAddr>| a.map(|a| a.ip().to_string()).unwrap_or_default();
        let (me, peer) = (ip(tcp.local_addr()), ip(tcp.peer_addr()));
        let ips = if player == 0 { [me, peer] } else { [peer, me] };
        let _ = udp.set_nonblocking(true);
        Direct { udp, tcp: Stream::new(tcp), ips }
    }
}

impl Link for Direct {
    fn send(&mut self, p: &[u8]) {
        let _ = self.udp.send(p);
    }
    fn recv(&mut self, buf: &mut [u8]) -> Option<usize> {
        udp_recv(&self.udp, buf)
    }
    fn send_msg(&mut self, m: &[u8]) -> io::Result<()> {
        self.tcp.send(&[m])
    }
    fn poll_msg(&mut self) -> io::Result<Option<Vec<u8>>> {
        self.tcp.poll()
    }
    fn ips(&self) -> [String; 2] {
        self.ips.clone()
    }
}

/// Por el servidor intermedio.
pub struct Relayed {
    udp: UdpSocket,
    tcp: Stream,
    /// El puesto del otro en la sala: el que mandó el último mensaje (None hasta entonces).
    peer: Option<u8>,
    code: String,
    /// Para no copiar en cada datagrama.
    out: Vec<u8>,
    inb: Vec<u8>,
}

impl Relayed {
    /// Entra en el servidor `addr` con la petición `ask` (crear una sala o unirse a una).
    pub fn connect(addr: &str, ask: &Ask) -> Result<Relayed, String> {
        let sa = proto::resolve(addr)?;
        let mut tcp = TcpStream::connect_timeout(&sa, Duration::from_secs(5))
            .map_err(|e| format!("no puedo conectar con el servidor {sa}: {e}"))?;
        let _ = tcp.set_read_timeout(Some(Duration::from_secs(10)));
        let hi = ask.encode();
        write_msg(&mut tcp, &hi).map_err(|e| format!("el servidor {sa}: {e}"))?;
        let reply = read_msg(&mut tcp).map_err(|e| format!("el servidor {sa} no contesta: {e}"))?;
        let (_slot, code, token) = proto::decode_reply(&reply).map_err(|e| format!("el servidor {sa}: {e}"))?;
        // UDP: que el servidor sepa desde dónde mandamos (puede ir por un router).
        let udp = UdpSocket::bind(("0.0.0.0", 0)).map_err(|e| format!("UDP: {e}"))?;
        udp.connect(sa).map_err(|e| format!("UDP con {sa}: {e}"))?;
        let _ = udp.set_read_timeout(Some(Duration::from_millis(100)));
        let mut reg = token.to_le_bytes().to_vec();
        reg.push(RELAY);
        let t0 = Instant::now();
        let mut b = [0u8; 64];
        loop {
            if t0.elapsed() > Duration::from_secs(10) {
                return Err(format!("el servidor {sa} no contesta por UDP (¿cortafuegos?)"));
            }
            let _ = udp.send(&reg);
            if let Ok(1) = udp.recv(&mut b) {
                if b[0] == RELAY {
                    break;
                }
            }
        }
        let _ = udp.set_read_timeout(None);
        let _ = udp.set_nonblocking(true);
        let mut out = token.to_le_bytes().to_vec();
        out.push(ALL);
        Ok(Relayed { udp, tcp: Stream::new(tcp), peer: None, code, out, inb: vec![0u8; 2048] })
    }

    /// El código de la sala.
    pub fn code(&self) -> &str {
        &self.code
    }

    /// El otro ya no cuenta (el anfitrión lo ha rechazado): el siguiente que mande un mensaje es el nuevo.
    pub fn forget_peer(&mut self) {
        self.peer = None;
    }
}

impl Link for Relayed {
    fn send(&mut self, p: &[u8]) {
        self.out.truncate(9);
        self.out.extend_from_slice(p);
        let _ = self.udp.send(&self.out);
    }
    fn recv(&mut self, buf: &mut [u8]) -> Option<usize> {
        loop {
            let n = udp_recv(&self.udp, &mut self.inb)?;
            // Solo lo del otro (y no las contestaciones del servidor al latido).
            if n >= 1 && self.inb[0] != RELAY && Some(self.inb[0]) == self.peer {
                let k = (n - 1).min(buf.len());
                buf[..k].copy_from_slice(&self.inb[1..1 + k]);
                return Some(k);
            }
        }
    }
    fn send_msg(&mut self, m: &[u8]) -> io::Result<()> {
        self.tcp.send(&[&[ALL], m])
    }
    fn poll_msg(&mut self) -> io::Result<Option<Vec<u8>>> {
        loop {
            let Some(m) = self.tcp.poll()? else { return Ok(None) };
            match m.split_first() {
                Some((&RELAY, [b'-', s])) if Some(*s) == self.peer => return Err(ErrorKind::NotConnected.into()),
                Some((&RELAY, _)) => {}
                Some((&src, body)) => {
                    self.peer = Some(src);
                    return Ok(Some(body.to_vec()));
                }
                None => {}
            }
        }
    }
    fn ips(&self) -> [String; 2] {
        [format!("sala {}", self.code), String::new()]
    }
}
