/* Puerto nativo: lo que el motor necesita para pintar fotogramas intermedios (port/crates/moh/src/interp.rs). El juego
 * va a 30 fotogramas por segundo; entre dos, el motor vuelve a pintar el último con la cámara y los modelos a medio
 * camino. Para eso tiene que saber de qué es cada vértice que proyecta el GTE (el escenario, un objeto, el arma, el
 * cielo) y con qué cámara se dibujó. Solo mira: no cambia nada de lo que hace el juego.
 * Lo incluyen display.c y objects.c (de LEVEL y LEVEL2P), solo con PORT. */

/* Qué se está dibujando: lo que proyecte el GTE desde ahora es de esto. */
#define PORT_DRAW_NONE 0  /* 2D, o no se sabe */
#define PORT_DRAW_WORLD 1 /* el escenario: compartimentos y marcas (quieto en el mundo) */
#define PORT_DRAW_VIEW 2  /* el arma y las manos del jugador que mira (van con la cámara) */
#define PORT_DRAW_OBJ 3   /* un objeto (`id`, su dirección): se empareja con el del fotograma anterior */
#define PORT_DRAW_SKY 4   /* estrellas y luna (solo giran con la cámara) */
void port_draw_tag(s32 kind, void *id);

/* La cámara con la que se monta el fotograma: la matriz de vista y la distancia de proyección. */
void port_draw_camera(MATRIX *view, s32 projDist);
