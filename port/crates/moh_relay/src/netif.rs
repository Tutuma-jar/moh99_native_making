//! Las direcciones IPv4 de este PC, cada una con el adaptador del que sale y qué clase de red es (la de casa, una VPN
//! como Radmin, ZeroTier o Hamachi, o una virtual de Windows), para enseñarlas y para buscar partidas en todas.
//!
//! En Windows se piden al sistema (`GetAdaptersAddresses`); en otros, de momento solo la de la interfaz que sale hacia
//! fuera.

use std::net::Ipv4Addr;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    /// La red de casa (Wi-Fi, Ethernet).
    Local,
    /// Una VPN de juegos o de empresa: los otros llegan por ella.
    Vpn,
    /// Una red virtual de Windows (Hyper-V, WSL): nadie de fuera llega por ella.
    Virtual,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Iface {
    pub ip: Ipv4Addr,
    pub prefix: u8,
    /// El nombre del adaptador en Windows («Wi-Fi», «Radmin VPN»…).
    pub name: String,
    pub kind: Kind,
}

impl Iface {
    /// «Wi-Fi (red local)», «Radmin VPN (VPN)».
    pub fn label(&self) -> String {
        let what = match self.kind {
            Kind::Local => "red local",
            Kind::Vpn => "VPN",
            Kind::Virtual => "virtual",
        };
        format!("{} ({what})", self.name)
    }

    /// La dirección de difusión de su red (para buscar partidas en ella).
    pub fn broadcast(&self) -> Ipv4Addr {
        let mask = if self.prefix == 0 { 0 } else { u32::MAX << (32 - self.prefix.min(32) as u32) };
        Ipv4Addr::from(u32::from(self.ip) | !mask)
    }

    /// Si `ip` es de su red.
    pub fn contains(&self, ip: Ipv4Addr) -> bool {
        let mask = if self.prefix == 0 { 0 } else { u32::MAX << (32 - self.prefix.min(32) as u32) };
        u32::from(ip) & mask == u32::from(self.ip) & mask
    }
}

const VPN_WORDS: &[&str] = &[
    "radmin", "hamachi", "zerotier", "tailscale", "wireguard", "openvpn", "tap-windows", "wintun", "nordlynx", "vpn",
];
const VIRTUAL_WORDS: &[&str] = &["hyper-v", "vethernet", "wsl", "virtualbox", "vmware", "loopback"];

/// Qué clase de red es, por el nombre y la descripción del adaptador.
pub fn classify(name: &str, desc: &str) -> Kind {
    let t = format!("{name} {desc}").to_ascii_lowercase();
    if VPN_WORDS.iter().any(|w| t.contains(w)) {
        Kind::Vpn
    } else if VIRTUAL_WORDS.iter().any(|w| t.contains(w)) {
        Kind::Virtual
    } else {
        Kind::Local
    }
}

/// La IP de la interfaz que sale hacia fuera (no manda nada).
pub fn default_ip() -> Option<Ipv4Addr> {
    let s = std::net::UdpSocket::bind("0.0.0.0:0").ok()?;
    s.connect("192.0.2.1:9").ok()?;
    match s.local_addr().ok()?.ip() {
        std::net::IpAddr::V4(ip) if !ip.is_unspecified() => Some(ip),
        _ => None,
    }
}

/// Las direcciones de este PC (sin la de bucle ni las automáticas 169.254), la de la red de casa primero.
pub fn list() -> Vec<Iface> {
    let mut v = query();
    if v.is_empty() {
        v.extend(default_ip().map(|ip| Iface { ip, prefix: 24, name: "red".into(), kind: Kind::Local }));
    }
    let main = default_ip();
    v.retain(|i| !i.ip.is_loopback() && !i.ip.is_link_local());
    v.sort_by_key(|i| (Some(i.ip) != main, i.kind as u8));
    v.dedup_by_key(|i| i.ip);
    v
}

/// Por qué red llega `ip` («Radmin VPN (VPN)», «este PC»…), según las redes de este PC.
pub fn source(ifaces: &[Iface], ip: std::net::IpAddr) -> String {
    let std::net::IpAddr::V4(ip) = ip else { return "IPv6".into() };
    if ip.is_loopback() || ifaces.iter().any(|i| i.ip == ip) {
        return "este PC".into();
    }
    ifaces.iter().find(|i| i.contains(ip)).map_or_else(|| "otra red".into(), Iface::label)
}

/// Las que sirven para que otros lleguen (sin las virtuales de Windows).
pub fn reachable(ifaces: &[Iface]) -> impl Iterator<Item = &Iface> {
    ifaces.iter().filter(|i| i.kind != Kind::Virtual)
}

/// `GetAdaptersAddresses` (iphlpapi), con solo los campos del principio de sus estructuras, que no cambian.
#[cfg(windows)]
fn query() -> Vec<Iface> {
    use std::ffi::c_void;

    #[repr(C)]
    struct Adapter {
        _len_index: u64,
        next: *const Adapter,
        _name: *const u8,
        first_unicast: *const Unicast,
        _anycast: *const c_void,
        _multicast: *const c_void,
        _dns: *const c_void,
        _dns_suffix: *const u16,
        description: *const u16,
        friendly_name: *const u16,
        _mac: [u8; 8],
        _mac_len: u32,
        _flags: u32,
        _mtu: u32,
        _if_type: u32,
        oper_status: u32,
    }
    #[repr(C)]
    struct SocketAddress {
        sockaddr: *const [u8; 8],
        _len: i32,
    }
    #[repr(C)]
    struct Unicast {
        _len_flags: u64,
        next: *const Unicast,
        address: SocketAddress,
        _prefix_origin: u32,
        _suffix_origin: u32,
        dad_state: u32,
        _valid: u32,
        _preferred: u32,
        _lease: u32,
        prefix: u8,
    }
    #[link(name = "iphlpapi")]
    extern "system" {
        fn GetAdaptersAddresses(family: u32, flags: u32, reserved: *mut c_void, out: *mut c_void, size: *mut u32)
            -> u32;
    }
    const AF_INET: u32 = 2;
    const SKIP_ANYCAST_MULTICAST_DNS: u32 = 0x2 | 0x4 | 0x8;
    const BUFFER_OVERFLOW: u32 = 111;
    const UP: u32 = 1;
    const PREFERRED: u32 = 4;

    unsafe fn wide(p: *const u16) -> String {
        if p.is_null() {
            return String::new();
        }
        let mut n = 0;
        while *p.add(n) != 0 {
            n += 1;
        }
        String::from_utf16_lossy(std::slice::from_raw_parts(p, n))
    }

    let mut size: u32 = 16 * 1024;
    let mut buf: Vec<u64>;
    loop {
        buf = vec![0u64; size as usize / 8 + 1];
        let r = unsafe {
            GetAdaptersAddresses(
                AF_INET,
                SKIP_ANYCAST_MULTICAST_DNS,
                std::ptr::null_mut(),
                buf.as_mut_ptr().cast(),
                &mut size,
            )
        };
        match r {
            0 => break,
            BUFFER_OVERFLOW => continue,
            _ => return Vec::new(),
        }
    }
    let mut out = Vec::new();
    let mut a = buf.as_ptr() as *const Adapter;
    // SAFETY: Windows deja en `buf` una lista enlazada de adaptadores, válida mientras viva `buf`.
    unsafe {
        while !a.is_null() {
            let ad = &*a;
            if ad.oper_status == UP {
                let name = wide(ad.friendly_name);
                let desc = wide(ad.description);
                let mut u = ad.first_unicast;
                while !u.is_null() {
                    let un = &*u;
                    let sa = &*un.address.sockaddr;
                    // sockaddr_in: familia (2 bytes), puerto (2), dirección (4).
                    if un.dad_state == PREFERRED && u16::from_le_bytes([sa[0], sa[1]]) == AF_INET as u16 {
                        let ip = Ipv4Addr::new(sa[4], sa[5], sa[6], sa[7]);
                        out.push(Iface { ip, prefix: un.prefix, name: name.clone(), kind: classify(&name, &desc) });
                    }
                    u = un.next;
                }
            }
            a = ad.next;
        }
    }
    out
}

#[cfg(not(windows))]
fn query() -> Vec<Iface> {
    Vec::new()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn broadcast_and_kind() {
        let i = Iface { ip: Ipv4Addr::new(26, 220, 1, 5), prefix: 8, name: "Radmin VPN".into(), kind: Kind::Vpn };
        assert_eq!(i.broadcast(), Ipv4Addr::new(26, 255, 255, 255));
        assert!(i.contains(Ipv4Addr::new(26, 1, 2, 3)));
        assert!(!i.contains(Ipv4Addr::new(192, 168, 1, 3)));
        assert_eq!(classify("Radmin VPN", "Famatech Radmin VPN Ethernet Adapter"), Kind::Vpn);
        assert_eq!(classify("vEthernet (WSL)", "Hyper-V Virtual Ethernet Adapter"), Kind::Virtual);
        assert_eq!(classify("Wi-Fi", "Intel(R) Wi-Fi 6 AX201"), Kind::Local);
        assert_eq!(classify("ZeroTier One [abc]", "ZeroTier Virtual Port"), Kind::Vpn);
    }
}
