//! Jugar en red: la pantalla partida (LEVEL2P) con cada jugador en su PC.
//!
//! Por la red solo van los mandos. Con el reloj del juego (clock.rs) y la misma entrada, el juego hace siempre lo mismo
//! (replay.rs lo comprueba), así que los dos PCs ejecutan la misma partida entera, desde el arranque, si en cada
//! retrazado los dos tienen los mismos mandos: es el *lockstep*. Lo que se pulsa en un retrazado se aplica unos
//! retrazados después (el retardo), para que le dé tiempo a llegar al otro PC; si en un retrazado aún no ha llegado lo
//! del otro, el juego espera.
//!
//! Para que esas esperas sean raras:
//! - El retardo se elige solo: al arrancar, el anfitrión mide la ida y vuelta con unos pings y pone el que hace falta
//!   (4 retrazados como poco). `MOH_NET_DELAY=n` lo fija.
//! - Los mandos solo cambian en los retrazados pares, que es lo que lee el juego (va a 30 fotogramas por segundo): en
//!   los impares se repiten los del anterior y lo pulsado o movido en ellos pasa al siguiente. Así, solo se espera en
//!   los pares.
//! - Sincronía del ritmo: cada paquete lleva el retrazado y la hora de quien lo manda, con lo que cada PC sabe cuánto
//!   va por delante del otro. El que va por delante se frena un poco en cada retrazado (1-2 ms) hasta igualarse, en vez
//!   de toparse con una espera entera.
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
//!
//! **Rollback** (`MOH_ROLLBACK=1` en el anfitrión, fase 7): en la partida, en vez de esperar los mandos del otro, cada
//! PC sigue con los que predice (los últimos que llegaron) y, cuando llegan los de verdad y no coinciden, vuelve al
//! savestate del primer retrazado equivocado y rehace hasta el presente sin pintar ni sonar (step.rs). Solo se predice
//! entre dos pasos del bucle (donde se puede guardar); en las transiciones (cargar, vida nueva) se espera como siempre.
//! Como mucho se va `MAX_PREDICT` retrazados por delante de lo que ha llegado; más, se espera. Las huellas que se
//! comparan y lo que se graba son solo de retrazados ya confirmados, y la huella deja fuera la VRAM.

use std::collections::{HashMap, HashSet, VecDeque};
use std::io::ErrorKind;
use std::net::{SocketAddr, TcpListener, TcpStream, ToSocketAddrs, UdpSocket};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::OnceLock;
use std::time::{Duration, Instant};

use crate::link::{Direct, Link, Relayed};
use moh_relay::proto::{put_str, read_msg, write_msg, Ask, Cur};
use crate::mouse::Mouse;

const MAGIC: &[u8; 8] = b"MOHNET\0\0";
/// Versión del protocolo: los dos tienen que hablar la misma.
const PROTO: u32 = 3;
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
/// Al arrancar, para medir la ida y vuelta: la hora de quien lo manda (ms), que vuelve tal cual en el PONG.
const PING: u8 = 6;
const PONG: u8 = 7;
/// Del anfitrión al arrancar: el retardo de la partida; el otro contesta DELAY_ACK.
const DELAY: u8 = 8;
const DELAY_ACK: u8 = 9;
/// Retardo mínimo, y por defecto si no se puede medir.
const MIN_DELAY: u32 = 4;
/// Un retrazado, en ms.
const VSYNC_MS: f32 = 1000.0 / 60.0;
/// Bytes de un mando en el paquete: botones u16, banderas u8 (bit 0: modo ratón), ratón i32 x, i32 y.
const INPUT_SIZE: usize = 11;
/// Con rollback: retrazados que se puede ir por delante de los mandos del otro que han llegado.
const MAX_PREDICT: usize = 16;
/// Con rollback: el retardo si el anfitrión no fija otro (un fotograma del juego).
const ROLLBACK_DELAY: u32 = 2;

#[derive(Clone, Copy, Default, PartialEq)]
struct Input {
    buttons: u16,
    mouse: Mouse,
}

struct Net {
    /// Con el otro PC (link.rs).
    link: Box<dyn Link>,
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
    /// El retardo; en el anfitrión, el fijado con MOH_NET_DELAY (si no, se mide al arrancar).
    delay: u32,
    fixed_delay: Option<u32>,
    /// El retardo ya está acordado (el que se une lo ha recibido; el anfitrión, la confirmación).
    delay_set: bool,
    delay_acked: bool,
    /// Idas y vueltas medidas con PING al arrancar (ms).
    pings: Vec<f32>,
    /// Para la hora de los paquetes (ms desde aquí).
    t0: Instant,
    /// La última hora del otro que ha llegado y cuándo, para devolvérsela (descontando lo que se tarda aquí).
    peer_ts: Option<(u32, Instant)>,
    /// Ida y vuelta (ms, media móvil) y cuántos retrazados va este PC por delante del otro (media móvil).
    rtt: Option<f32>,
    adv: f32,
    /// Lo pulsado y movido en un retrazado impar, que pasa al siguiente par.
    pend_buttons: u16,
    pend_mouse: (i32, i32),
    /// Lo que este PC se ha frenado para no ir por delante.
    slowed: Duration,
    /// Con rollback (lo decide el anfitrión).
    rollback: bool,
    /// Los mandos del otro que se han predicho, por retrazado, hasta que llegan los de verdad.
    pred: HashMap<u32, Input>,
    /// El primer retrazado predicho mal: hay que volver a él (step.rs).
    rollback_to: Option<u32>,
    /// Huellas tomadas con mandos aún sin confirmar: se mandan cuando ya no pueden cambiar.
    tent: std::collections::BTreeMap<u32, u64>,
    /// Vueltas atrás: cuántas, retrazados rehechos, la más honda y el tiempo.
    rollbacks: u32,
    resim_frames: u64,
    max_depth: u32,
    rb_time: Duration,
}

/// Lo que deja el saludo: la conexión con el otro PC, el retardo, la ficha de la partida y, en el que se une, la
/// bienvenida del anfitrión (su entorno y su tarjeta), que se aplica al empezar (`begin`), no antes: el menú
/// (menu.rs) puede dejar a medias un saludo y empezar otro.
pub struct Joined {
    link: Box<dyn Link>,
    delay: u32,
    token: u64,
    welcome: Option<Welcome>,
}

struct Welcome {
    env: Vec<(String, String)>,
    card: Vec<u8>,
}

type Handshake = Result<Joined, String>;
/// El saludo del anfitrión, que se hace en otro hilo mientras la ventana enseña la sala de espera (`wait_peer`).
static mut PENDING: Option<(std::sync::mpsc::Receiver<Handshake>, String)> = None;
/// Para los saludos que no se cancelan (sin menú).
static NEVER: AtomicBool = AtomicBool::new(false);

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

/// Una variable de entorno puesta y que no es 0.
fn env_flag(name: &str) -> bool {
    std::env::var(name).is_ok_and(|v| !v.is_empty() && v != "0")
}

/// El nombre de la sala en el servidor: `MOH_ROOM_NAME` o «Partida de» y el nombre del PC.
fn room_name() -> String {
    std::env::var("MOH_ROOM_NAME").ok().filter(|v| !v.trim().is_empty()).unwrap_or_else(|| {
        format!("Partida de {}", std::env::var("COMPUTERNAME").unwrap_or_else(|_| "alguien".into()))
    })
}

fn fail(msg: &str) -> ! {
    crate::log!("red: {msg}");
    std::process::exit(2);
}

// --- Mensajes del saludo.

/// Lo que comprueba el saludo: la huella del juego y la del disco.
fn fingerprints() -> (u64, u64) {
    (crate::replay::exe_hash(), crate::psx::cd::fingerprint())
}

/// Se llama al arrancar, antes que replay::init (el que se une recibe aquí el entorno del anfitrión). Sin MOH_HOST ni
/// MOH_JOIN no hace nada. Con `MOH_RELAY=ip:puerto`, por el servidor intermedio (link.rs): `MOH_HOST` (con cualquier
/// valor) crea una sala y `MOH_JOIN` es el código de la sala.
pub fn init() {
    let host = std::env::var("MOH_HOST").ok().filter(|v| !v.is_empty());
    let join = std::env::var("MOH_JOIN").ok().filter(|v| !v.is_empty());
    let relay = std::env::var("MOH_RELAY").ok().filter(|v| !v.is_empty());
    if host.is_none() && join.is_none() {
        return;
    }
    if std::env::var_os("MOH_REPLAY").is_some() {
        fail("MOH_REPLAY no se puede usar en red");
    }
    match (host, join) {
        (Some(v), None) => {
            // En red, cada uno ve su vista a pantalla completa (gfx.rs, `port_fullview`), salvo MOH_FULLVIEW=0; va
            // en el entorno que se manda al otro.
            if std::env::var_os("MOH_FULLVIEW").is_none() {
                std::env::set_var("MOH_FULLVIEW", "1");
            }
            let (tx, rx) = std::sync::mpsc::channel();
            let shown = match relay {
                Some(r) => {
                    let name = room_name();
                    let ask = Ask::Create { max: 2, name: name.clone(), public: !env_flag("MOH_ROOM_PRIVATE") };
                    let link = Relayed::connect(&r, &ask).unwrap_or_else(|e| fail(&e));
                    let code = link.code().to_string();
                    crate::log!(
                        "red: sala {code} «{}» en el servidor {r}{}: el otro se une con ese código",
                        name,
                        if env_flag("MOH_ROOM_PRIVATE") { ", privada" } else { "" }
                    );
                    std::thread::spawn(move || {
                        let _ = tx.send(relay_host_handshake(link, &NEVER));
                    });
                    format!("sala {code}")
                }
                None => {
                    // «7777» escucha en todas las direcciones; «127.0.0.1:7777», solo en esa.
                    let bind: SocketAddr = match v.trim().parse::<u16>() {
                        Ok(port) => SocketAddr::from(([0, 0, 0, 0], port)),
                        Err(_) => v
                            .trim()
                            .parse()
                            .unwrap_or_else(|_| fail(&format!("MOH_HOST: «{v}» no es un puerto ni ip:puerto"))),
                    };
                    std::thread::spawn(move || {
                        let _ = tx.send(host_handshake(bind, &NEVER));
                    });
                    local_ip()
                }
            };
            unsafe { PENDING = Some((rx, shown)) };
        }
        (None, Some(addr)) => {
            let j = match relay {
                Some(r) => relay_join_handshake(&r, &addr),
                None => join_handshake(&addr, Duration::from_secs(60)),
            };
            begin(j.unwrap_or_else(|e| fail(&e)), 1);
        }
        _ => fail("MOH_HOST y MOH_JOIN a la vez"),
    }
}

/// La IP de este PC en la red local (la de la interfaz que sale hacia fuera; no manda nada).
fn local_ip() -> String {
    (|| {
        let s = UdpSocket::bind("0.0.0.0:0").ok()?;
        s.connect("192.0.2.1:9").ok()?;
        let ip = s.local_addr().ok()?.ip();
        (!ip.is_unspecified()).then(|| ip.to_string())
    })()
    .unwrap_or_else(|| "127.0.0.1".to_string())
}

/// En el anfitrión, con la ventana ya abierta y antes de arrancar el juego: enseña la sala de espera hasta que alguien
/// se une (el saludo va en otro hilo).
pub fn wait_peer() {
    let Some((rx, me)) = (unsafe { (*std::ptr::addr_of_mut!(PENDING)).take() }) else {
        return;
    };
    let t0 = Instant::now();
    WAITING.store(true, Ordering::Relaxed);
    let hs = loop {
        match rx.try_recv() {
            Ok(h) => break h.unwrap_or_else(|e| fail(&e)),
            Err(std::sync::mpsc::TryRecvError::Empty) => crate::lobby::waiting_frame(&me),
            Err(_) => fail("el saludo se ha cortado"),
        }
    };
    crate::lobby::waiting_end();
    WAITING.store(false, Ordering::Relaxed);
    crate::clock::forgive(t0.elapsed());
    begin(hs, 0);
}

/// Ya hay alguien al otro lado: se juega en red. `player`: 0 el anfitrión, 1 el que se une.
pub fn begin(j: Joined, player: usize) {
    let Joined { link, delay, token, welcome } = j;
    if let Some(w) = welcome {
        // El entorno del anfitrión: lo que cambia lo que hace el juego tiene que ser igual en los dos.
        for k in crate::replay::ENV {
            std::env::remove_var(k);
        }
        for (k, v) in &w.env {
            std::env::set_var(k, v);
        }
        crate::log!("red: entorno del anfitrión {:?}; su tarjeta, solo en memoria", w.env);
        let _ = CARD.set(w.card);
    }
    // 0: el anfitrión lo mide al arrancar (`start`); hasta entonces, el mínimo.
    let fixed_delay = (player == 0 && delay > 0).then_some(delay);
    let delay = if delay == 0 { MIN_DELAY } else { delay };
    let now = Instant::now();
    let lag = Duration::from_millis(env_num("MOH_NET_LAG", 0));
    let loss = env_num("MOH_NET_LOSS", 0u32).min(100);
    crate::log!(
        "red: conectados; jugador {}, retardo {}",
        player + 1,
        match (player, fixed_delay) {
            (0, Some(d)) => format!("{d} retrazados (MOH_NET_DELAY)"),
            (0, None) => "automático".to_string(),
            _ => "el que diga el anfitrión".to_string(),
        }
    );
    if !lag.is_zero() || loss > 0 {
        crate::log!("red: simulando {} ms de retardo y {loss} % de paquetes perdidos al mandar", lag.as_millis());
    }
    unsafe {
        NET = Some(Net {
            link,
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
            delay,
            fixed_delay,
            delay_set: false,
            delay_acked: false,
            pings: Vec::new(),
            t0: now,
            peer_ts: None,
            rtt: None,
            adv: 0.0,
            pend_buttons: 0,
            pend_mouse: (0, 0),
            slowed: Duration::ZERO,
            rollback: player == 0 && std::env::var("MOH_ROLLBACK").is_ok_and(|v| v != "0"),
            pred: HashMap::new(),
            rollback_to: None,
            tent: Default::default(),
            rollbacks: 0,
            resim_frames: 0,
            max_depth: 0,
            rb_time: Duration::ZERO,
        });
    }
}

// --- El saludo, igual directo que por el servidor: el que se une manda HELLO y el anfitrión contesta `W` (la
// bienvenida) o `R` y por qué no.

fn hello() -> Vec<u8> {
    let (exe, disc) = fingerprints();
    let mut hello = MAGIC.to_vec();
    hello.extend_from_slice(&PROTO.to_le_bytes());
    hello.extend_from_slice(&exe.to_le_bytes());
    hello.extend_from_slice(&disc.to_le_bytes());
    hello
}

/// En el anfitrión: si el que se une puede jugar con este PC.
fn check_hello(hello: &[u8]) -> Result<(), String> {
    let (exe, disc) = fingerprints();
    let mut c = Cur(hello);
    (|| {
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
    .unwrap_or_else(|| Err("saludo incompleto".to_string()))
}

fn reject(why: &str) -> Vec<u8> {
    let mut r = vec![b'R'];
    r.extend_from_slice(why.as_bytes());
    r
}

/// La bienvenida del anfitrión: el retardo, la ficha de la partida, el entorno que cambia lo que hace el juego y la
/// tarjeta de memoria.
fn welcome(delay: u32) -> (Vec<u8>, u64) {
    let token = Instant::now().elapsed().as_nanos() as u64
        ^ std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_nanos() as u64);
    let mut w = vec![b'W'];
    w.extend_from_slice(&delay.to_le_bytes());
    w.extend_from_slice(&token.to_le_bytes());
    let env: Vec<(&str, String)> = crate::replay::ENV.iter().filter_map(|k| Some((*k, std::env::var(k).ok()?))).collect();
    w.extend_from_slice(&(env.len() as u32).to_le_bytes());
    for (k, v) in &env {
        put_str(&mut w, k);
        put_str(&mut w, v);
    }
    let card = crate::psx::card::image();
    w.extend_from_slice(&(card.len() as u32).to_le_bytes());
    w.extend_from_slice(&card);
    (w, token)
}

/// En el que se une: la respuesta del anfitrión (`from`, para los mensajes): el retardo, la ficha y su bienvenida.
fn on_welcome(reply: &[u8], from: &str) -> Result<(u32, u64, Welcome), String> {
    if reply.first() == Some(&b'R') {
        return Err(format!("{from} no me deja entrar: {}", String::from_utf8_lossy(&reply[1..])));
    }
    let mut c = Cur(reply);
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
    let Some((delay, token, env, card)) = parsed else { return Err(format!("{from}: respuesta que no entiendo")) };
    Ok((delay, token, Welcome { env, card }))
}

/// 0 (o sin poner): automático.
fn host_delay() -> u32 {
    env_num("MOH_NET_DELAY", 0u32).min(30)
}

/// Espera en `bind` a que alguien se una, hasta que `stop` se ponga.
fn host_handshake(bind: SocketAddr, stop: &AtomicBool) -> Handshake {
    let port = bind.port();
    let listener = TcpListener::bind(bind).map_err(|e| format!("no puedo escuchar en {bind} (TCP): {e}"))?;
    let udp = UdpSocket::bind(bind).map_err(|e| format!("no puedo escuchar en {bind} (UDP): {e}"))?;
    let _ = listener.set_nonblocking(true);
    let delay = host_delay();
    crate::log!("red: esperando al otro jugador en el puerto {port}");
    // Mientras se espera, el lanzador de otro PC de la red local la encuentra (lan.rs); deja de contestar al volver.
    let _lan = crate::lan::announce(bind);
    loop {
        if stop.load(Ordering::Relaxed) {
            return Err("cancelado".into());
        }
        let (mut tcp, from) = match listener.accept() {
            Ok(a) => a,
            Err(_) => {
                std::thread::sleep(Duration::from_millis(50));
                continue;
            }
        };
        // En Windows la conexión aceptada hereda el «no esperar» del que escucha.
        let _ = tcp.set_nonblocking(false);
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
        if let Err(why) = check_hello(&hello) {
            crate::log!("red: rechazo a {from}: {why}");
            let _ = write_msg(&mut tcp, &reject(&why));
            continue;
        }
        let (w, token) = welcome(delay);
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
                    let _ = udp.set_read_timeout(None);
                    return Ok(Joined { link: Box::new(Direct::new(udp, tcp, 0)), delay, token, welcome: None });
                }
                _ => {}
            }
        }
        crate::log!("red: {from} no ha llegado por UDP (¿cortafuegos?); espero a otro");
    }
}

/// Se une a `addr` (ip:puerto); si no llega, lo intenta durante `patience` (el otro puede estar aún arrancando).
fn join_handshake(addr: &str, patience: Duration) -> Handshake {
    let Some(sa): Option<SocketAddr> = addr.to_socket_addrs().ok().and_then(|mut a| a.next()) else {
        return Err(format!("no entiendo «{addr}» (ip:puerto)"));
    };
    crate::log!("red: conectando con {sa}");
    let t0 = Instant::now();
    let mut tcp = loop {
        match TcpStream::connect_timeout(&sa, Duration::from_secs(2)) {
            Ok(s) => break s,
            Err(e) if t0.elapsed() > patience => {
                crate::log!("red: no puedo conectar con {sa}: {e}");
                return Err(format!("nadie contesta en {sa}"));
            }
            Err(_) => std::thread::sleep(Duration::from_millis(500)),
        }
    };
    let _ = tcp.set_read_timeout(Some(Duration::from_secs(30)));
    let _ = tcp.set_nodelay(true);
    write_msg(&mut tcp, &hello()).map_err(|e| format!("no puedo saludar a {sa}: {e}"))?;
    let reply = read_msg(&mut tcp).map_err(|e| format!("{sa} no contesta: {e}"))?;
    let (delay, token, welcome) = on_welcome(&reply, &sa.to_string())?;
    let udp = UdpSocket::bind(("0.0.0.0", 0)).map_err(|e| format!("UDP: {e}"))?;
    udp.connect(sa).map_err(|e| format!("UDP con {sa}: {e}"))?;
    let _ = udp.set_read_timeout(Some(Duration::from_millis(100)));
    let mut hi = vec![HI];
    hi.extend_from_slice(&token.to_le_bytes());
    let t0 = Instant::now();
    let mut buf = [0u8; 64];
    while t0.elapsed() < Duration::from_secs(10) {
        let _ = udp.send(&hi);
        if let Ok(9) = udp.recv(&mut buf) {
            if buf[0] == HI_ACK && buf[1..9] == token.to_le_bytes() {
                let _ = udp.set_read_timeout(None);
                let link = Box::new(Direct::new(udp, tcp, 1));
                return Ok(Joined { link, delay, token, welcome: Some(welcome) });
            }
        }
    }
    Err(format!("{sa} no contesta por UDP (¿cortafuegos, o el puerto UDP sin abrir en su router?)"))
}

/// El anfitrión, con la sala ya creada en el servidor: espera a que alguien salude, hasta que `stop` se ponga.
fn relay_host_handshake(mut link: Relayed, stop: &AtomicBool) -> Handshake {
    let delay = host_delay();
    loop {
        if stop.load(Ordering::Relaxed) {
            return Err("cancelado".into());
        }
        let hello = match link.wait_msg(Duration::from_millis(200)) {
            Ok(h) => h,
            Err(e) if e.kind() == ErrorKind::TimedOut => continue,
            // El que estaba saludando se ha ido: a esperar a otro.
            Err(e) if e.kind() == ErrorKind::NotConnected => {
                link.forget_peer();
                continue;
            }
            Err(e) => return Err(format!("el servidor ha cortado: {e}")),
        };
        if let Err(why) = check_hello(&hello) {
            crate::log!("red: rechazo al que se une: {why}");
            let _ = link.send_msg(&reject(&why));
            link.forget_peer();
            continue;
        }
        let (w, token) = welcome(delay);
        if let Err(e) = link.send_msg(&w) {
            crate::log!("red: no puedo contestar al que se une: {e}");
            link.forget_peer();
            continue;
        }
        crate::log!("red: se ha unido el jugador 2 (por el servidor)");
        return Ok(Joined { link: Box::new(link), delay, token, welcome: None });
    }
}

fn relay_join_handshake(relay: &str, code: &str) -> Handshake {
    let code = code.trim().to_ascii_uppercase();
    crate::log!("red: uniéndome a la sala {code} del servidor {relay}");
    let mut link = Relayed::connect(relay, &Ask::Join(code.clone()))?;
    link.send_msg(&hello()).map_err(|e| format!("no puedo saludar al anfitrión: {e}"))?;
    let reply = link.wait_msg(Duration::from_secs(30)).map_err(|e| format!("el anfitrión no contesta: {e}"))?;
    let (delay, token, welcome) = on_welcome(&reply, "el anfitrión")?;
    Ok(Joined { link: Box::new(link), delay, token, welcome: Some(welcome) })
}

// --- Para el menú (menu.rs): lo mismo que con las variables de entorno, sin cerrar el juego si algo falla.

/// Lo que el anfitrión pone antes de saludar (va en su bienvenida): la sala de antes de la partida, cada uno su vista
/// a pantalla completa y, si se quiere, rollback.
pub fn host_env(rollback: bool) {
    std::env::set_var("MOH_LOBBY", "1");
    if std::env::var_os("MOH_FULLVIEW").is_none() {
        std::env::set_var("MOH_FULLVIEW", "1");
    }
    if rollback {
        std::env::set_var("MOH_ROLLBACK", "1");
    } else {
        std::env::remove_var("MOH_ROLLBACK");
    }
}

/// Espera en el puerto `port` a que alguien se una: en todas las direcciones, o solo en `MOH_BIND` (las pruebas, con
/// 127.0.0.1, para que Windows no pregunte por el cortafuegos).
pub fn host_direct(port: u16, stop: &AtomicBool) -> Result<Joined, String> {
    let ip: std::net::IpAddr =
        std::env::var("MOH_BIND").ok().and_then(|v| v.trim().parse().ok()).unwrap_or([0, 0, 0, 0].into());
    host_handshake(SocketAddr::new(ip, port), stop)
}

/// Crea una sala en el servidor `server`; devuelve la conexión y el código.
pub fn create_room(server: &str, name: &str, public: bool) -> Result<(Relayed, String), String> {
    let link = Relayed::connect(server, &Ask::Create { max: 2, name: name.to_string(), public })?;
    let code = link.code().to_string();
    crate::log!("red: sala {code} «{name}» en el servidor {server}{}", if public { "" } else { ", privada" });
    Ok((link, code))
}

/// Con la sala creada, espera a que alguien se una.
pub fn host_room(link: Relayed, stop: &AtomicBool) -> Result<Joined, String> {
    relay_host_handshake(link, stop)
}

/// Se une a una partida directa (`addr`: ip:puerto).
pub fn join_direct(addr: &str) -> Result<Joined, String> {
    join_handshake(addr, Duration::from_secs(8))
}

/// Se une a la sala `code` del servidor `server`.
pub fn join_room(server: &str, code: &str) -> Result<Joined, String> {
    relay_join_handshake(server, code)
}

impl Net {
    /// La hora de los paquetes: ms desde la conexión.
    fn ms(&self) -> u32 {
        self.t0.elapsed().as_millis() as u32
    }

    /// Pone el retardo antes de que el juego pida ningún mando.
    fn set_delay(&mut self, d: u32) {
        debug_assert_eq!(self.frame, 0);
        self.delay = d;
        self.local = vec![Input::default(); d as usize];
        self.remote = vec![Input::default(); d as usize];
        self.peer_ack = d;
    }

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
            self.link.send(&pkt);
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
        // Para la sincronía: el retrazado de aquí, la hora de aquí y la del otro de vuelta.
        p.extend_from_slice(&self.frame.to_le_bytes());
        p.extend_from_slice(&self.ms().to_le_bytes());
        let echo = self.peer_ts.map_or(u32::MAX, |(ts, got)| ts.wrapping_add(got.elapsed().as_millis() as u32));
        p.extend_from_slice(&echo.to_le_bytes());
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
            self.link.send(&p);
        }
        let mut buf = [0u8; 2048];
        while let Some(n) = self.link.recv(&mut buf) {
            let p = buf[..n].to_vec();
            self.on_packet(&p);
        }
    }

    fn on_packet(&mut self, p: &[u8]) {
        let mut c = Cur(p);
        match c.u8() {
            Some(HI) => {
                // El otro no ha recibido la respuesta al saludo.
                let mut ack = vec![HI_ACK];
                ack.extend_from_slice(&self.token.to_le_bytes());
                self.link.send(&ack);
                self.last_recv = Instant::now();
            }
            Some(BYE) => end(0, "el otro jugador ha salido"),
            Some(READY) => {
                self.peer_ready = true;
                self.last_recv = Instant::now();
            }
            Some(PING) => {
                if let Some(ts) = c.u32() {
                    let mut r = vec![PONG];
                    r.extend_from_slice(&ts.to_le_bytes());
                    self.send_raw(r);
                }
                self.last_recv = Instant::now();
            }
            Some(PONG) => {
                if let Some(ts) = c.u32() {
                    self.pings.push(self.ms().wrapping_sub(ts) as f32);
                }
                self.last_recv = Instant::now();
            }
            Some(DELAY) => {
                if let Some(d) = c.u32() {
                    if !self.delay_set && self.frame == 0 && self.player == 1 {
                        self.set_delay(d.clamp(1, 30));
                        self.rollback = c.u8() == Some(1);
                        self.delay_set = true;
                        crate::log!(
                            "red: retardo {d} retrazados (≈ {:.0} ms), elegido por el anfitrión{}",
                            d as f32 * VSYNC_MS,
                            if self.rollback { ", con rollback" } else { "" }
                        );
                    }
                    self.send_raw(vec![DELAY_ACK]);
                }
                self.last_recv = Instant::now();
            }
            Some(DELAY_ACK) => {
                self.delay_acked = true;
                self.last_recv = Instant::now();
            }
            Some(INPUT) => {
                self.peer_ready = true;
                // Si llegan mandos, el otro ya tiene el retardo (la confirmación se ha podido perder).
                self.delay_acked = true;
                let ok = (|| {
                    let ack = c.u32()?;
                    let (peer_frame, ts, echo) = (c.u32()?, c.u32()?, c.u32()?);
                    let now = Instant::now();
                    if self.peer_ts.is_none_or(|(old, _)| ts.wrapping_sub(old) < u32::MAX / 2) {
                        self.peer_ts = Some((ts, now));
                    }
                    if echo != u32::MAX {
                        let r = self.ms().wrapping_sub(echo) as f32;
                        if r < 5000.0 {
                            self.rtt = Some(self.rtt.map_or(r, |old| old * 0.9 + r * 0.1));
                        }
                    }
                    // Cuánto va este PC por delante: su retrazado menos el del otro ahora (el del paquete más lo que
                    // ha tardado en llegar, media ida y vuelta).
                    if let Some(rtt) = self.rtt {
                        let peer_now = peer_frame as f32 + rtt / 2.0 / VSYNC_MS;
                        self.adv = self.adv * 0.95 + (self.frame as f32 - peer_now) * 0.05;
                    }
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
                        let f = first + i as u32;
                        if f == self.remote.len() as u32 {
                            if let Some(p) = self.pred.remove(&f) {
                                if p != input {
                                    self.rollback_to = Some(self.rollback_to.map_or(f, |m| m.min(f)));
                                }
                            }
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

    /// Con rollback: los mandos del otro que se suponen para el retrazado `f` (aún no han llegado): los últimos que
    /// llegaron de un retrazado par; en los impares, sin movimiento del ratón (como hace el otro).
    fn predict(&self, f: u32) -> Input {
        let n = self.remote.len();
        let e = if n == 0 { Input::default() } else { self.remote[(n - 1) & !1] };
        if f % 2 == 1 {
            Input { buttons: e.buttons, mouse: Mouse { on: e.mouse.on, dx: 0, dy: 0 } }
        } else {
            e
        }
    }

    /// El mando del otro para el retrazado `f`: el que llegó o, si no, el predicho (que se apunta para comparar).
    fn remote_or_predict(&mut self, f: u32) -> Input {
        if (f as usize) < self.remote.len() {
            return self.remote[f as usize];
        }
        let p = self.predict(f);
        self.pred.insert(f, p);
        p
    }

    /// Con rollback: hasta dónde ya no puede cambiar nada (los mandos de antes han llegado y no hay que volver atrás
    /// antes): manda las huellas tomadas hasta ahí y escribe lo grabado.
    fn settle(&mut self) {
        let limit = (self.remote.len() as u32).min(self.rollback_to.unwrap_or(u32::MAX));
        while let Some(e) = self.tent.first_entry() {
            if *e.key() > limit {
                break;
            }
            let (f, h) = e.remove_entry();
            self.local_hash.insert(f, h);
            self.recent.push_back((f, h));
            if self.recent.len() > SEND_HASHES {
                self.recent.pop_front();
            }
            self.compare(f);
        }
        crate::replay::flush(limit);
    }

    /// Compara la huella del retrazado `f` si ya están las dos.
    fn compare(&mut self, f: u32) {
        let (Some(&a), Some(&b)) = (self.local_hash.get(&f), self.remote_hash.get(&f)) else {
            return;
        };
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

// --- La sala de espera (lobby.rs): mensajes (link.rs), sin esperar.

/// Las IPs del jugador 1 y del 2.
pub fn ips() -> Option<[String; 2]> {
    net().map(|n| n.link.ips())
}

/// Manda un mensaje de la sala al otro.
pub fn lobby_send(body: &[u8]) {
    let Some(n) = net() else { return };
    if n.link.send_msg(body).is_err() {
        peer_gone();
    }
}

fn peer_gone() -> ! {
    end(0, "el otro jugador ha salido")
}

/// Se acaba la partida en red (`why`, para moh.log y el menú): si se entró desde el menú, se vuelve a él.
fn end(code: i32, why: &str) -> ! {
    crate::log!("red: {why}");
    crate::menu::back_to_menu(why);
    std::process::exit(code);
}

/// Los mensajes de la sala que han llegado del otro. Si se ha ido, se acaba.
pub fn lobby_recv() -> Vec<Vec<u8>> {
    let Some(n) = net() else { return Vec::new() };
    let mut out = Vec::new();
    loop {
        match n.link.poll_msg() {
            Ok(Some(m)) => out.push(m),
            Ok(None) => return out,
            Err(_) => peer_gone(),
        }
    }
}

/// Al salir de la sala, hacia la partida: el rato en la sala no cuenta para el reloj ni para dar al otro por perdido.
pub fn lobby_done(spent: Duration) {
    crate::clock::forgive(spent);
    if let Some(n) = net() {
        n.last_recv = Instant::now();
        n.last_send = Instant::now();
    }
}

/// Al salir: avisa al otro (varias veces, por si se pierde alguno).
pub fn bye() {
    let Some(s) = net() else { return };
    for _ in 0..3 {
        s.link.send(&[BYE]);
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
            end(4, "el otro jugador no arranca");
        }
    }
    // Por si el otro aún no ha oído el nuestro: lo oirá o verá llegar los mandos.
    s.send_raw(vec![READY]);
    agree_delay(s);
    WAITING.store(false, Ordering::Relaxed);
    crate::log!("red: los dos listos ({} ms esperando al otro)", t0.elapsed().as_millis());
}

/// El retardo de la partida, antes del primer mando. El anfitrión, si no está fijado, mide la ida y vuelta con unos
/// pings y pone el que cubre lo que tarda un mando en llegar y en leerse (nunca menos de `MIN_DELAY`, y par: los mandos
/// cambian en los retrazados pares), y se lo manda al otro hasta que lo confirma.
fn agree_delay(s: &mut Net) {
    let deadline = Instant::now() + s.timeout;
    let check = || {
        if Instant::now() >= deadline {
            end(4, "el otro jugador no contesta al arrancar");
        }
    };
    if s.player == 1 {
        while !s.delay_set {
            if s.last_send.elapsed() >= RESEND {
                s.send_raw(vec![READY]);
                s.last_send = Instant::now();
            }
            std::thread::sleep(Duration::from_millis(1));
            s.poll();
            check();
        }
        return;
    }
    let d = match s.fixed_delay {
        Some(d) => d,
        None if s.rollback => {
            crate::log!("red: con rollback; retardo {ROLLBACK_DELAY} retrazados");
            ROLLBACK_DELAY
        }
        None => {
            // 16 pings, uno cada 10 ms, y hasta medio segundo para las respuestas.
            let t0 = Instant::now();
            let mut sent = 0;
            while t0.elapsed() < Duration::from_millis(500) && s.pings.len() < 16 {
                if sent < 16 && t0.elapsed() >= Duration::from_millis(10 * sent) {
                    let mut p = vec![PING];
                    p.extend_from_slice(&s.ms().to_le_bytes());
                    s.send_raw(p);
                    sent += 1;
                }
                std::thread::sleep(Duration::from_millis(1));
                s.poll();
            }
            let mut v = s.pings.clone();
            v.sort_by(|a, b| a.total_cmp(b));
            if v.is_empty() {
                crate::log!("red: no he podido medir la ida y vuelta; retardo {MIN_DELAY}");
                MIN_DELAY
            } else {
                let med = v[v.len() / 2];
                let p90 = v[(v.len() * 9 / 10).min(v.len() - 1)];
                // Lo que tarda en llegar un mando: media ida y vuelta, más lo que varía, más hasta un retrazado hasta
                // que el otro lo lee, más un margen; y un retrazado más porque los mandos cambian de dos en dos.
                let need = med / 2.0 + 2.0 * (p90 - med) + VSYNC_MS + 8.0;
                let d = ((need / VSYNC_MS).ceil() as u32 + 1).max(MIN_DELAY).min(30);
                let d = d + d % 2;
                s.rtt = Some(med);
                crate::log!(
                    "red: ida y vuelta {med:.1} ms (varía hasta {p90:.1}, {} pings): retardo {d} retrazados (≈ {:.0} ms)",
                    v.len(),
                    d as f32 * VSYNC_MS
                );
                d
            }
        }
    };
    s.set_delay(d);
    s.delay_set = true;
    while !s.delay_acked {
        if s.last_send.elapsed() >= RESEND {
            let mut p = vec![DELAY];
            p.extend_from_slice(&d.to_le_bytes());
            p.push(s.rollback as u8);
            s.send_raw(p);
            s.last_send = Instant::now();
        }
        std::thread::sleep(Duration::from_millis(1));
        s.poll();
        check();
    }
}

/// Al principio de cada retrazado (`n`: los que ya han pasado), después de replay::on_vsync.
pub fn on_vsync(n: u32) {
    let Some(s) = net() else { return };
    let resim = crate::psx::sys::resim();
    if s.test_desync == Some(n) && !resim {
        // El último byte de la RAM del juego (el final del montón, que no se usa).
        let ram = crate::overlay::ram();
        unsafe { *(ram.as_ptr().add(ram.len() - 1) as *mut u8) ^= 0x5A };
        crate::log!("red: MOH_NET_TEST_DESYNC: cambiado un byte de la memoria en el retrazado {n}");
    }
    if n % HASH_EVERY != 0 {
        return;
    }
    let h = crate::replay::frame_hash();
    if s.rollback {
        // Puede que haya que rehacer este retrazado: se manda cuando ya no pueda cambiar (`settle`).
        s.tent.insert(n, h);
    } else {
        s.local_hash.insert(n, h);
        s.recent.push_back((n, h));
        if s.recent.len() > SEND_HASHES {
            s.recent.pop_front();
        }
        s.compare(n);
    }
    if resim {
        return;
    }
    // Lo ya comparado o demasiado viejo se olvida.
    let old = n.saturating_sub(600);
    s.local_hash.retain(|&f, _| f >= old);
    s.remote_hash.retain(|&f, _| f >= old);
    s.done.retain(|&f| f >= old);
    if n > 0 && n % 1200 == 0 {
        crate::log!(
            "red: retrazado {n}: {} esperas al otro ({} ms en total), {} huellas iguales, ida y vuelta {:.1} ms, \
             retardo {}, {:+.2} retrazados por delante, {} ms frenado{}",
            s.stalls,
            s.stall_time.as_millis(),
            s.compared,
            s.rtt.unwrap_or(-1.0),
            s.delay,
            s.adv,
            s.slowed.as_millis(),
            if s.desync.is_some() { ", DESINCRONIZADA" } else { "" }
        );
        if s.rollback {
            crate::log!(
                "red: rollback: {} vueltas atrás, {} retrazados rehechos (la más honda, {}), {:.2} ms de media",
                s.rollbacks,
                s.resim_frames,
                s.max_depth,
                s.rb_time.as_secs_f64() * 1000.0 / s.rollbacks.max(1) as f64
            );
        }
    }
}

// --- Para el rollback (step.rs).

/// La partida va con rollback.
pub fn rollback_active() -> bool {
    net().is_some_and(|s| s.rollback)
}

/// Al rehacer: el retrazado en curso ya se jugó una vez (sus mandos se saben) y no es uno nuevo.
pub fn resim_frame() -> bool {
    net().is_some_and(|s| crate::psx::sys::vsync_count().wrapping_sub(1) < s.frame)
}

/// Lee lo que ha llegado y, si hay que volver atrás, a qué retrazado (y lo olvida).
pub fn poll_rollback() -> Option<u32> {
    let s = net()?;
    s.poll();
    let m = s.rollback_to.take()?;
    (m < s.frame).then_some(m)
}

/// Mandos del otro que han llegado: antes de esto no hay que volver nunca.
pub fn confirmed() -> u32 {
    net().map_or(0, |s| s.remote.len() as u32)
}

/// Hay que guardar la partida antes del retrazado `f`: usará mandos predichos y puede haber que volver a él (los
/// mandos solo cambian en los pares, así que el primero que puede salir mal siempre es par).
pub fn needs_save(f: u32) -> bool {
    net().is_some_and(|s| s.rollback && f % 2 == 0 && f as usize >= s.remote.len())
}

/// Una vuelta atrás de `depth` retrazados que ha tardado `t`.
pub fn note_rollback(depth: u32, t: Duration) {
    if let Some(s) = net() {
        s.rollbacks += 1;
        s.resim_frames += depth as u64;
        s.max_depth = s.max_depth.max(depth);
        s.rb_time += t;
    }
}

/// Entre dos pasos, después de volver atrás si hacía falta: manda lo que ya no puede cambiar.
pub fn settle() {
    if let Some(s) = net().filter(|s| s.rollback) {
        s.settle();
    }
}

/// La entrada de este retrazado en red: `buttons` y `mouse` son los de este PC (en los 16 bits del puerto 1); devuelve
/// los dos puertos y el ratón de cada jugador, iguales en los dos PCs. Si aún no ha llegado lo del otro, espera
/// (atendiendo la ventana con `pump`, que dice si sigue abierta).
pub fn input(buttons: u16, mouse: Mouse, pump: &mut dyn FnMut() -> bool) -> (u32, [Mouse; 2]) {
    let s = net().expect("net::input sin red");
    let compose = |s: &Net, me: Input, other: Input| {
        let (p1, p2) = if s.player == 0 { (me, other) } else { (other, me) };
        (p1.buttons as u32 | (p2.buttons as u32) << 16, [p1.mouse, p2.mouse])
    };
    // Rehaciendo (rollback): los mandos de este PC ya están y los del otro, o han llegado o se vuelven a predecir.
    let f = crate::psx::sys::vsync_count().wrapping_sub(1);
    if crate::psx::sys::resim() && f < s.frame {
        let me = s.local[f as usize];
        let other = s.remote_or_predict(f);
        return compose(s, me, other);
    }
    let n = s.frame as usize;
    s.frame += 1;
    // Los mandos solo cambian en los retrazados pares (el juego los lee a 30 por segundo): en los impares se repite el
    // anterior, sin movimiento del ratón, y lo de este retrazado pasa al siguiente. Lo mismo, con lo del otro.
    let idx = s.local.len();
    let input = if idx % 2 == 1 {
        let prev = s.local[idx - 1];
        s.pend_buttons |= buttons;
        s.pend_mouse = (s.pend_mouse.0.saturating_add(mouse.dx), s.pend_mouse.1.saturating_add(mouse.dy));
        Input { buttons: prev.buttons, mouse: Mouse { on: prev.mouse.on, dx: 0, dy: 0 } }
    } else {
        let (px, py) = std::mem::take(&mut s.pend_mouse);
        Input {
            buttons: buttons | std::mem::take(&mut s.pend_buttons),
            mouse: Mouse { on: mouse.on, dx: mouse.dx.saturating_add(px), dy: mouse.dy.saturating_add(py) },
        }
    };
    s.local.push(input);
    s.poll();
    s.send();
    if n % 2 == 1 && s.remote.len() == n {
        let prev = s.remote[n - 1];
        s.remote.push(Input { buttons: prev.buttons, mouse: Mouse { on: prev.mouse.on, dx: 0, dy: 0 } });
    }
    // Con rollback, entre dos pasos se sigue con lo predicho mientras no se vaya demasiado por delante; si no (o en una
    // transición), se espera a lo del otro.
    let can_predict = s.rollback && crate::step::at_boundary();
    let missing = |s: &Net| if can_predict { s.remote.len() + MAX_PREDICT <= n } else { s.remote.len() <= n };
    if missing(s) {
        WAITING.store(true, Ordering::Relaxed);
        let t0 = Instant::now();
        let mut last_pump = t0;
        let mut said = Duration::ZERO;
        let mut faded = false;
        while missing(s) {
            std::thread::sleep(Duration::from_millis(1));
            // La cola de sonido se acaba: que se apague suave en vez de cortarse en seco.
            if !faded && t0.elapsed() >= Duration::from_millis(100) {
                crate::audio::fade_out();
                faded = true;
            }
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
                end(4, &format!("el otro jugador no contesta desde hace {} s", s.timeout.as_secs()));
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
    // El que va por delante se frena un poco, para que el otro le alcance sin que nadie tenga que pararse.
    if !crate::clock::is_fast() && s.adv > 1.0 {
        let d = Duration::from_millis(if s.adv > 3.0 { 2 } else { 1 });
        std::thread::sleep(d);
        crate::clock::forgive(d);
        s.slowed += d;
    }
    let me = s.local[n];
    let other = s.remote_or_predict(n as u32);
    if s.rollback && !can_predict {
        s.settle();
    }
    compose(s, me, other)
}
