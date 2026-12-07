//! Pedir al router que abra un puerto (UPnP IGD), y su IP pública. Solo la biblioteca estándar: SSDP para encontrar
//! el router, su descripción por HTTP y las acciones por SOAP.

use std::io::{Read, Write};
use std::net::{IpAddr, Ipv4Addr, SocketAddr, TcpStream, UdpSocket};
use std::time::{Duration, Instant};

const SERVICES: [&str; 3] = [
    "urn:schemas-upnp-org:service:WANIPConnection:2",
    "urn:schemas-upnp-org:service:WANIPConnection:1",
    "urn:schemas-upnp-org:service:WANPPPConnection:1",
];

/// El router, con el servicio que abre puertos.
#[derive(Clone, Debug)]
pub struct Gateway {
    host: SocketAddr,
    control: String,
    service: String,
    /// La IP de este PC en la red del router (a la que se manda lo que entra por el puerto).
    pub local_ip: Ipv4Addr,
}

/// Busca el router (espera como mucho `wait`).
pub fn discover(wait: Duration) -> Result<Gateway, String> {
    let sock = UdpSocket::bind(("0.0.0.0", 0)).map_err(|e| e.to_string())?;
    let _ = sock.set_read_timeout(Some(Duration::from_millis(100)));
    let targets = ["urn:schemas-upnp-org:device:InternetGatewayDevice:1", SERVICES[1], SERVICES[2]];
    let send = |st: &str| {
        let m = format!(
            "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: {st}\r\n\r\n"
        );
        let _ = sock.send_to(m.as_bytes(), "239.255.255.250:1900");
    };
    for st in targets {
        send(st);
    }
    let t0 = Instant::now();
    let mut tried = Vec::new();
    let mut last_err = "el router no contesta a UPnP (puede que lo tenga apagado)".to_string();
    let mut buf = [0u8; 2048];
    while t0.elapsed() < wait {
        let Ok((n, _)) = sock.recv_from(&mut buf) else {
            continue;
        };
        let text = String::from_utf8_lossy(&buf[..n]);
        let Some(loc) = header(&text, "location") else { continue };
        if tried.contains(&loc) {
            continue;
        }
        tried.push(loc.clone());
        match gateway_at(&loc) {
            Ok(g) => return Ok(g),
            Err(e) => last_err = e,
        }
    }
    Err(last_err)
}

fn header(text: &str, name: &str) -> Option<String> {
    text.lines().find_map(|l| {
        let (k, v) = l.split_once(':')?;
        k.trim().eq_ignore_ascii_case(name).then(|| v.trim().to_string())
    })
}

/// «http://host:puerto/ruta» → (host:puerto, ruta).
fn split_url(url: &str) -> Option<(SocketAddr, String)> {
    let rest = url.strip_prefix("http://")?;
    let (hp, path) = match rest.find('/') {
        Some(i) => (&rest[..i], rest[i..].to_string()),
        None => (rest, "/".to_string()),
    };
    let (h, p) = match hp.rsplit_once(':') {
        Some((h, p)) => (h, p.parse().ok()?),
        None => (hp, 80),
    };
    Some((SocketAddr::new(h.parse().ok()?, p), path))
}

fn gateway_at(location: &str) -> Result<Gateway, String> {
    let (host, path) = split_url(location).ok_or_else(|| format!("dirección del router rara: {location}"))?;
    let (_, body) = http(host, &format!("GET {path} HTTP/1.1\r\nHost: {host}\r\nConnection: close\r\n\r\n"))?;
    // Cada <service> con su tipo y su controlURL.
    let mut found: Vec<(String, String)> = Vec::new();
    let mut rest = body.as_str();
    while let Some(i) = rest.find("<service>") {
        let end = rest[i..].find("</service>").map_or(rest.len(), |e| i + e);
        let block = &rest[i..end];
        if let (Some(t), Some(c)) = (tag(block, "serviceType"), tag(block, "controlURL")) {
            found.push((t, c));
        }
        rest = &rest[end.min(rest.len())..];
        if rest.len() <= "</service>".len() {
            break;
        }
        rest = &rest["</service>".len()..];
    }
    let (service, control) = SERVICES
        .iter()
        .find_map(|s| found.iter().find(|(t, _)| t == s).cloned())
        .ok_or("el router no deja abrir puertos por UPnP")?;
    let control = if control.starts_with("http://") {
        split_url(&control).map(|(_, p)| p).unwrap_or(control)
    } else if control.starts_with('/') {
        control
    } else {
        format!("/{control}")
    };
    let local_ip = UdpSocket::bind(("0.0.0.0", 0))
        .and_then(|s| {
            s.connect(host)?;
            s.local_addr()
        })
        .ok()
        .and_then(|a| match a.ip() {
            IpAddr::V4(ip) => Some(ip),
            _ => None,
        })
        .ok_or("no sé cuál es la IP de este PC en la red del router")?;
    Ok(Gateway { host, control, service, local_ip })
}

fn tag(text: &str, name: &str) -> Option<String> {
    let open = format!("<{name}>");
    let i = text.find(&open)? + open.len();
    let j = text[i..].find(&format!("</{name}>"))? + i;
    Some(text[i..j].trim().to_string())
}

/// Manda una petición HTTP y devuelve el código y el cuerpo.
fn http(host: SocketAddr, request: &str) -> Result<(u32, String), String> {
    let mut s = TcpStream::connect_timeout(&host, Duration::from_secs(3)).map_err(|e| format!("el router: {e}"))?;
    let _ = s.set_read_timeout(Some(Duration::from_secs(5)));
    s.write_all(request.as_bytes()).map_err(|e| format!("el router: {e}"))?;
    let mut raw = Vec::new();
    let _ = s.read_to_end(&mut raw);
    let text = String::from_utf8_lossy(&raw).into_owned();
    let (head, body) = text.split_once("\r\n\r\n").ok_or("el router contesta algo que no entiendo")?;
    let code = head.split_whitespace().nth(1).and_then(|c| c.parse().ok()).unwrap_or(0);
    let chunked = header(head, "transfer-encoding").is_some_and(|v| v.eq_ignore_ascii_case("chunked"));
    Ok((code, if chunked { unchunk(body) } else { body.to_string() }))
}

fn unchunk(mut body: &str) -> String {
    let mut out = String::new();
    while let Some((size, rest)) = body.split_once("\r\n") {
        let Ok(n) = usize::from_str_radix(size.split(';').next().unwrap_or("").trim(), 16) else { break };
        if n == 0 || rest.len() < n {
            break;
        }
        out.push_str(&rest[..n]);
        body = rest[n..].trim_start_matches("\r\n");
    }
    out
}

impl Gateway {
    fn soap(&self, action: &str, args: &[(&str, String)]) -> Result<String, String> {
        let mut a = String::new();
        for (k, v) in args {
            a.push_str(&format!("<{k}>{v}</{k}>"));
        }
        let body = format!(
            "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" \
             s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:{action} xmlns:u=\"{}\">{a}\
             </u:{action}></s:Body></s:Envelope>",
            self.service
        );
        let req = format!(
            "POST {} HTTP/1.1\r\nHost: {}\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"{}#{action}\"\r\n\
             Content-Length: {}\r\nConnection: close\r\n\r\n{body}",
            self.control,
            self.host,
            self.service,
            body.len()
        );
        let (code, resp) = http(self.host, &req)?;
        if code == 200 {
            Ok(resp)
        } else {
            let why = tag(&resp, "errorDescription").unwrap_or_else(|| format!("error {code}"));
            let num = tag(&resp, "errorCode").map(|c| format!(" ({c})")).unwrap_or_default();
            Err(format!("el router no quiere: {why}{num}"))
        }
    }

    /// La IP pública que dice tener el router.
    pub fn external_ip(&self) -> Result<Ipv4Addr, String> {
        let r = self.soap("GetExternalIPAddress", &[])?;
        tag(&r, "NewExternalIPAddress")
            .and_then(|ip| ip.parse().ok())
            .ok_or_else(|| "el router no sabe su IP pública".into())
    }

    /// Si el router dice que está conectado a Internet él mismo. Un router detrás de otro (el de la compañía) suele
    /// decir que no («Disconnected») y no dar su IP pública: abrir el puerto en él no basta.
    pub fn connected(&self) -> Result<bool, String> {
        let r = self.soap("GetStatusInfo", &[])?;
        Ok(tag(&r, "NewConnectionStatus").is_some_and(|s| s.eq_ignore_ascii_case("Connected")))
    }

    /// Lo que se puede decir de la IP pública: si se llega desde Internet y por qué no.
    pub fn reach(&self) -> Reach {
        match self.external_ip() {
            Ok(ip) if is_public(ip) => Reach::Public(ip),
            Ok(ip) => Reach::NotPublic(Some(ip)),
            Err(e) => match self.connected() {
                Ok(false) => Reach::NotPublic(None),
                _ => Reach::Unknown(e),
            },
        }
    }

    /// Abre `port` (`proto`: "TCP" o "UDP") hacia este PC.
    pub fn add_port(&self, proto: &str, port: u16, desc: &str) -> Result<(), String> {
        let args = |lease: u32| {
            vec![
                ("NewRemoteHost", String::new()),
                ("NewExternalPort", port.to_string()),
                ("NewProtocol", proto.to_string()),
                ("NewInternalPort", port.to_string()),
                ("NewInternalClient", self.local_ip.to_string()),
                ("NewEnabled", "1".to_string()),
                ("NewPortMappingDescription", desc.to_string()),
                ("NewLeaseDuration", lease.to_string()),
            ]
        };
        // Sin caducidad; hay routers que solo aceptan con caducidad: un día (se renueva al encender).
        self.soap("AddPortMapping", &args(0)).or_else(|_| self.soap("AddPortMapping", &args(86400))).map(|_| ())
    }

    /// Cierra lo que abrió `add_port`.
    pub fn remove_port(&self, proto: &str, port: u16) -> Result<(), String> {
        self.soap(
            "DeletePortMapping",
            &[("NewRemoteHost", String::new()), ("NewExternalPort", port.to_string()), ("NewProtocol", proto.into())],
        )
        .map(|_| ())
    }
}

/// Si desde Internet se llega a este router.
#[derive(Clone, Debug)]
pub enum Reach {
    /// Sí, por esta IP.
    Public(Ipv4Addr),
    /// No: su IP no es pública (la que dice, o ninguna si dice no estar conectado): hay otro router delante o la
    /// compañía comparte la IP (CG-NAT).
    NotPublic(Option<Ipv4Addr>),
    Unknown(String),
}

impl Reach {
    /// Para enseñarlo, en una frase.
    pub fn explain(&self, port: u16) -> String {
        match self {
            Reach::Public(ip) => format!("Desde Internet se llega por {ip}:{port}."),
            Reach::NotPublic(ip) => format!(
                "Tu router no está directamente en Internet{}: casi siempre es que hay otro router delante (el de tu \
                 compañía), o que la compañía comparte tu IP con otros clientes (CG-NAT). Abrir el puerto en este \
                 router no basta: ábrelo también en el de la compañía hacia este router (o pon uno de los dos en modo \
                 puente), o usa un servidor alquilado. En tu red local sí se puede jugar.",
                ip.map(|i| format!(" (dice tener la IP {i}, que no es pública)")).unwrap_or_default()
            ),
            Reach::Unknown(e) => format!("No sé si desde Internet se llega: el router no dice su IP pública ({e})."),
        }
    }
}

/// Una IP a la que se puede llegar desde Internet: no es de una red privada ni de las que las compañías comparten
/// entre clientes (CG-NAT, 100.64.0.0/10).
pub fn is_public(ip: Ipv4Addr) -> bool {
    let o = ip.octets();
    !(ip.is_private()
        || ip.is_loopback()
        || ip.is_link_local()
        || ip.is_unspecified()
        || ip.is_broadcast()
        || (o[0] == 100 && (o[1] & 0xC0) == 64))
}
