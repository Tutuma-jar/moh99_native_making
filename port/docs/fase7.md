# Fase 7: cimientos para la web y para más jugadores

## Contexto

La fase 6 está cerrada. Incluye:
- juego en red por lockstep;
- sala con elección de personaje y votación de mapa;
- sonidos de los menús en la sala;
- cada PC oye desde su jugador;
- fundidos a todo el ancho en panorámico;
- retraso automático y sincronía de ritmo;
- medición con MOH_PROFILE.

Objetivo a largo plazo del usuario (memoria `long-term-goal-web-multiplayer`):
- jugar en el navegador sin instalar nada;
- partidas de 4 a 8 jugadores;
- mods y mapas propios;
- buscar y unirse a partidas desde una web;
- que siga funcionando en local con la carpeta portátil, con un solo código y dos destinos.

Lo que impide hoy llegar a eso:
- **Bucle bloqueante.** El juego corre dentro de su propia pila C, con bucles anidados y VSync en medio del fotograma. El navegador exige devolver el control en cada fotograma, y wasm no permite copiar la pila.
- **Rollback inviable.** Para hacer rollback hay que guardar y restaurar el estado. Repetir fotogramas cuesta unos 25 ms cada uno, de los que unos 23 son el rasterizador por software de DrawOTag; la lógica son unos 1,4 ms. Por eso hay que poder simular sin dibujar.
- **Solo Windows.** La plataforma depende de Windows: parches `jmp` en tiempo de ejecución (graft.rs), la pila fija en asm, UDP crudo, minifb y user32, y `Instant`.


## Hallazgos que sostienen el plan

- **Casi no hay estado en la pila entre fotogramas de LEVEL2P.** Todo está en globales.
  - `Level_Run` (`src/level2p/main_loop.c:895`) son 4 bucles anidados (nivel, carga, vida, fotograma) que solo miran `g_LevelFlags`. Se pueden reescribir como una máquina de estados con una variable de fase.
  - En `main` (`src/main/main_text2.c:621`) solo vive `ov` entre fotogramas.
- **Los 2 ticks de VSync del fotograma están a mitad de fotograma.** Están dentro de `Frame_Sync` (`src/level/idle.c:59`), al que se llega por `DrawFrame` (`src/level2p/display.c:162`) → `Frame_Flush` tras dibujar la vista 1. Entre las consultas de VSync corre trabajo de ocio que es lógica de verdad: mensajes, spawn, borrados y `CompStream_Step`.
- **Esperas anidadas fuera del bucle del fotograma:**
  - `Music_Stop`: 2 VSync, en cada vida nueva.
  - `ShutdownSystem`: 2.
  - `Screen_ShowImage`, el fundido de salida: un bucle de render propio con locales grandes en la pila.
  - `main`: 4 + 11 VSync al cambiar de overlay.

  Las lecturas del CD ya son síncronas en el puerto.
- **Hay un puntero a la pila guardado en un global:** `g_pFloorPos` (`src/level/floor.c:228`). Hay que vigilarlo al hacer savestates.
- **La sala** (`lobby.rs`) ya es «una llamada, un fotograma» (`waiting_frame` y `show`). Solo su bucle `run` bloquea.

## Pasos de la fase 7 (en este orden)

1. **Un fotograma por llamada en LEVEL2P (C bajo `#ifdef PORT` + Rust).**
   - El motor tiene el bucle: `port_step()` avanza un fotograma del juego y vuelve.
   - Bajo PORT, `Level_Run` pasa a ser una máquina de estados con la fase en un global.
   - `MainLoop`, `DrawFrame` y `Frame_Sync` se parten en la frontera de los ticks: la mitad A llega hasta la vista 1 enviada y vuelve; el motor hace los 2 ticks; la mitad B ejecuta el ocio con un número fijo de pasos y la vista 2.
   - Las transiciones (cargar, vida nueva, fundido de salida, cambio de overlay) se quedan de momento como llamadas «de transición», que pueden bloquear en nativo.
   - Primero se ve si se puede mantener el orden exacto de los efectos para que las huellas de las grabaciones no cambien. Si no se puede, se acepta una nueva línea base determinista: se vuelve a grabar y se compara grabar y repetir y la red.
   - **Hecho** (2026-12-06). Se ha mantenido el orden exacto: el bucle nuevo y el de siempre (`MOH_STEP=0`) dan la
     misma memoria con la misma grabación, salvo direcciones de la pila de paso en el scratchpad. La fase y la etapa
     de `Frame_SyncStep` viven en el motor (`step.rs`, `port_step_state`): los savestates tienen que guardarlas.
     `g_pFloorPos` ya no se escribe bajo PORT (nadie lo lee). Las grabaciones de antes no se comparan con las de
     ahora (cambia el C, y con él la memoria).
2. **Simular sin dibujar.**
   - Hace falta una bandera de «re-simulación» que se salte la construcción de la OT, DrawOTag, la presentación y el sonido.
   - El dibujo escribe estado que la lógica lee (explorado; nada cambiado aún):
     - **Pose y articulaciones.** `Obj_UpdatePose` solo se llama al dibujar (`objects.c:157,207`, `camera.c:69`). `jointPos` solo lo escribe el *skinning* del dibujo (`skin.rs`). Lo leen:
       - los puntos de impacto: `obj_collide.c:1206,1349` (en 2P, el cuerpo del otro solo se calcula si la otra vista lo ve);
       - el origen del disparo: `projectile.c:826-836` y `level2p/player.c:2864` (las manos solo se calculan en la vista de su jugador);
       - las cámaras: `camera.c:100-150`.
     - **`Player_PoseBody`** (`level2p/player.c:3338`) avanza `armFrame` una vez por cada vista que ve al jugador.
     - **`drawn`, `seen` y `offscreenLeft`** dependen de la cámara (`objects.c:110-133,1863`). `Obj_DrawAll` (`objects.c:1494`) borra objetos y manda `MSG_OFFSCREEN` desde el dibujo. Los scripts los preguntan (`anim_cmd.c:1036,1932`).
     - **`Player_UpdateAim`** proyecta con la GTE (`gte_rtps`) usando lo que dejó el dibujo: `SetGeomScreen`/`SetGeomOffset` y el estrechado panorámico.
     - **Contadores que solo usa el dibujo:** destellos `flash->frames`, fotogramas de sprites y humo, y `PROJ_FROM_START`. El quemado de `comp.rs` es permanente y solo en la vista 1.
     - En LEVEL2P el dibujo no usa `rand()`. En LEVEL sí: las estrellas y el cielo de `sky.c`.
   - Propuesta, bajo una bandera de PORT para no cambiar un jugador ni las grabaciones:
     - Un `Sim_EndTick()` al final de cada paso de la lógica que calcula:
       - la pose y las articulaciones (un *skinning* que solo escriba las articulaciones);
       - `Player_PoseBody` una vez;
       - `Attachment_Place`;
       - la visibilidad contra las cámaras de todos los jugadores, con el borrado por fuera de pantalla.
     - El dibujo pasa a ser de solo lectura.
     - `Player_UpdateAim` fija su propia GTE.
   - Se comprueba que, con y sin dibujo, las huellas de la lógica sean iguales.
   - **Hecho de otra forma, más sencilla** (2026-12-06). Medido: casi todo el coste es pintar píxeles (el
     rasterizador y el espejo de la tarjeta gráfica), no montar el dibujo. Y el juego no lee la VRAM (no usa
     StoreImage; MoveImage solo copia dentro de la VRAM). Así que no hace falta que el dibujo sea de solo lectura:
     el C corre entero, con su pose, su visibilidad y sus tablas, y solo la GPU deja de pintar las primitivas
     (`gpu::set_nodraw`; se siguen haciendo el estado de la GPU y las copias y subidas a la VRAM). Lo único que
     cambia es la VRAM. Comprobado: una grabación entera repetida sin pintar da todas las huellas iguales salvo la
     VRAM (`MOH_NODRAW=1 MOH_REPLAY_IGNORE=vram`), y cada retrazado cuesta 0,4-0,6 ms en vez de 6-7. Para el paso 4:
     la huella que se cambian los PCs en red tiene que dejar fuera la VRAM, y al rehacer fotogramas no se presenta
     ni sale sonido.
3. **Savestates por memcpy (`savestate.rs`).**
   - Se guardan:
     - las regiones de `replay.rs` (RAM, overlay, scratch, VRAM, RAM de la SPU);
     - el estado del motor: voces e IRQ de la SPU, `clock`, `sys` (TICKS/POLLS), `pad`, el entorno de la GPU, la GTE y CD/stream.
   - Sin pila C, gracias al paso 1.
   - Prueba: guardar, seguir M fotogramas, restaurar y repetir con los mismos mandos; las huellas tienen que ser iguales. Se mide el tiempo.
   - **Hecho** (2026-12-07): `savestate.rs`, en memoria. Comprobado con `MOH_SAVESTATE_TEST` repitiendo una grabación
     (todas las huellas iguales también en los retrazados rehechos) y con `MOH_SAVESTATE_SKIP` (sin la SPU, el reloj o
     el scratchpad, falla en la primera vuelta; sin el GTE no, porque el juego lo vuelve a cargar antes de usarlo).
     6,2 MB; guardar 1,4 ms y restaurar 1 ms. Si hace falta bajarlo: no copiar los overlays que no están cargados y
     copiar solo lo que haya cambiado de la RAM del juego (4 MB).
   - Para el paso 4: al volver atrás, el reloj del tiempo real (`clock::advance`) no debe esperar en los retrazados
     rehechos, ni presentarse ni sonar; la copia de la VRAM de la tarjeta gráfica se sube entera al restaurar.
4. **Rollback con transporte abstracto.**
   - Predecir que el otro mantiene sus mandos, y re-simular sin dibujar al llegar los reales.
   - El transporte va detrás de un trait: UDP en nativo y WebSocket/WebRTC más adelante.
   - Un servidor de relé sin cabeza, para N jugadores y para entrar a mitad de partida.
   - **Hecho, la primera parte** (2026-12-07): el rollback (`MOH_ROLLBACK=1`, net.rs y step.rs). Decisiones:
     - solo se predice entre dos pasos del bucle; en las transiciones (VSync anidados) se espera, así que siempre
       hay un savestate para volver;
     - se guarda antes de cada retrazado par que usa mandos predichos (el primero que puede salir mal siempre es par),
       sin la VRAM y reutilizando la memoria;
     - la predicción es repetir los últimos mandos pares que llegaron (con el ratón incluido);
     - las huellas en red y lo grabado son solo de retrazados confirmados, y sin la VRAM;
     - retardo 2 retrazados, como mucho 16 por delante.
   - **Hecho, la segunda parte** (2026-12-07):
     - el transporte, detrás del trait `Link` (link.rs): datagramas y mensajes; el directo (UDP+TCP) y el del servidor;
     - el servidor intermedio, `crates/moh_relay` (solo std, sin el juego): salas con código de hasta 16 puestos,
       reenvía mensajes por TCP y datagramas por UDP y avisa cuando alguien entra o sale (`MOH_RELAY`, y `MOH_JOIN`
       con el código);
     - el lanzador: rollback, y crear o unirse por el servidor (enseña el código de la sala).
     Probado con dos procesos por el servidor: sin red mala, lockstep sin esperas; con 60 ms y 5 % de pérdidas, con
     rollback; grabaciones iguales.
   - **Hecho, la tercera parte** (2026-12-07): el servidor de partidas para todos:
     - el protocolo, compartido, en `moh_relay::proto` (versión 2): salas con nombre, públicas o privadas, y la lista
       de las que tienen sitio; los mensajes valen tal cual para WebSocket;
     - el núcleo del servidor como biblioteca (`moh_relay::server`), con UPnP (`moh_relay::upnp`: abrir el puerto, la
       IP pública y si es CG-NAT) y `servidor.ini`;
     - la ventana del servidor (`crates/moh_server`) y el servidor sin ventana (`moh_relay`, para Linux);
     - en el lanzador, la lista de partidas del servidor y la de la red local (`src/lan.rs`, pregunta y respuesta por
       UDP en el 7778), para entrar con un clic.
     Para la web faltará: la puerta WebSocket en el servidor (y un dominio con certificado, `wss://`) y la página de
     partidas.
     Falta: entrar a mitad de partida (mandar un savestate al que llega: con 2 jugadores solo sirve para volver tras
     un corte, así que va con el paso 7) y probar en dos PCs de verdad.
   - **Hecho, la cuarta parte** (2026-12-07): jugar en red desde el juego, como uno de hoy:
     - el menú del motor al arrancar (`src/menu.rs`, con los gráficos de la sala): la campaña (el juego original) o
       jugar en red, con la lista de partidas (red local, VPN y servidor), crear partida (directa o en el servidor) y
       unirse con código o dirección; escribe con el teclado (`MOH_TYPE` para las pruebas) y vuelve al menú si el otro
       se va;
     - los saludos de net.rs devuelven el error en vez de cerrar el juego, y el anfitrión puede cancelar la espera;
     - las direcciones de este PC con el adaptador del que salen y si es la red local o una VPN
       (`moh_relay::netif`, `GetAdaptersAddresses`), en el menú, el lanzador y la ventana del servidor; la búsqueda en
       la red local pregunta en cada una (así encuentra las partidas de Radmin).
     Probado con dos procesos: directa elegida en la lista y por el servidor; grabaciones iguales.
5. **Capa de plataforma y build wasm32:**
   - elegir las funciones al enlazar en vez de los `jmp` de graft.rs;
   - prefijos en compilación en vez de objcopy;
   - los datos de splat como C o blobs;
   - `web-time`, AudioWorklet, WebGPU/WebGL2 vía wgpu, Gamepad API y Pointer Lock;
   - la imagen del disco la pone el usuario (IndexedDB), sin alojar datos del juego.
6. **Servicio web de partidas:** una web estática y un servidor de salas y emparejamiento que reutiliza el relé. La carpeta portátil sigue funcionando sin él.
7. **De 4 a 8 jugadores en LEVEL2P:** primero investigar los arrays de 2 jugadores, las vistas, el marcador y los mapas; luego implementar.

Primera tanda: los pasos 1 a 3, con prueba y commit en cada uno; al terminar el 3 se revisa el plan.

## Verificación (en cada paso)

- grabar y repetir con las huellas iguales;
- la red entre dos procesos sin «DESINCRONIZADA»;
- MATCHING OK (`port/tools/verify_matching.sh`);
- en el paso 3, la prueba de guardar, restaurar y repetir, con los tiempos.
