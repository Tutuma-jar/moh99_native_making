//! El servidor de partidas de moh: el protocolo (compartido con el juego y el lanzador), el servidor y la apertura del
//! puerto en el router. Solo la biblioteca estándar, para compilarlo igual para Windows y para un servidor Linux.
//!
//! - `moh_relay` (main.rs): el servidor sin ventana, para un servidor alquilado o una consola.
//! - `crates/moh_server`: el mismo servidor con su ventana, para ponerlo en marcha en un PC de casa.

pub mod config;
pub mod netif;
pub mod proto;
pub mod server;
pub mod upnp;
