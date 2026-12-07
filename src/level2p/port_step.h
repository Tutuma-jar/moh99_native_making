/* Solo en el puerto nativo (main_loop.c lo incluye bajo PORT): Level_Run por pasos, para que el bucle lo lleve el
   motor (port/crates/moh/src/step.rs) y el juego le devuelva el control en cada VSync en vez de esperarlo dentro de
   su propia pila. Es lo que necesitan el navegador (que exige volver en cada fotograma) y los savestates del rollback
   (que no pueden copiar la pila de C).

   Level2P_Step hace lo mismo que el Level_Run original, en el mismo orden: los cuatro bucles anidados (nivel, carga,
   vida y fotograma) son aquí una fase en g_PortLvPhase, y el fotograma se parte en los VSync de Frame_Sync
   (MainLoop_Head, Frame_SyncStep y MainLoop_Tail). Lo que no es el fotograma (cargar el nivel, una vida nueva, salir)
   sigue siendo una llamada de una vez, con sus VSync dentro. */

/* Motor: llama a `step` hasta que devuelve 0 y hace un VSync cada vez que devuelve 1. `frame` es el marco de
   Level_Run: el motor pone la pila de `step` a una distancia fija de él, para que las direcciones de la pila que el
   juego guarda en su memoria no dependan del motor. */
void port_level_loop(s32 (*step)(void), void *frame);
/* 0 con MOH_STEP=0: Level_Run hace su bucle de siempre, con los VSync dentro (para comparar los dos). */
s32 port_step_enabled(void);

void MainLoop_Head(void);
void MainLoop_Tail(void);
s32 Frame_SyncStep(void);
s32 *port_step_state(void);

enum {
    LV_LEVEL,  /* el bucle de fuera: ¿salir? */
    LV_LOAD,   /* el de la carga: InitLevel y el anuncio */
    LV_LIFE,   /* el de la vida: vida nueva o reaparición */
    LV_FRAME,  /* el del fotograma: pausa o MainLoop_Head */
    LV_SYNC    /* los VSync del fotograma y MainLoop_Tail */
};

/* La fase vive en el motor (step.rs, port_step_state), no en la memoria del juego: así la memoria es la misma con un
   bucle y con el otro, y las grabaciones se pueden comparar. Los savestates la guardan con el resto del motor. */
#define g_PortLvPhase (port_step_state()[0])

/* Avanza el nivel hasta el siguiente VSync (devuelve 1: el motor lo hace y vuelve a llamar) o hasta que Level_Run
   habría vuelto (devuelve 0). */
static s32 Level2P_Step(void) {
    for (;;) {
        switch (g_PortLvPhase) {
        case LV_LEVEL:
            if (!(g_LevelFlags & LVL_EXITS)) {
                g_PortLvPhase = LV_LOAD;
                break;
            }
            /* Salida del nivel según lo pedido. */
            if (g_LevelFlags & LVL_EXIT_RESTART) {
                LevelExit3_Stub();
                Level_Exit(EXIT_RESTART);
                g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
            } else if (g_LevelFlags & LVL_EXIT_WON) {
                LevelExit4_Stub();
                Level_Exit(EXIT_WON);
                g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
            } else if (g_LevelFlags & (LVL_EXIT_MENU | LVL_EXIT_MENU2)) {
                Level_Exit(EXIT_MENU);
                g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
            }
            return 0;
        case LV_LOAD:
            if (g_LevelFlags & (LVL_EXITS | LVL_RELOAD)) {
                /* Fin de la carga: recargar cuenta como nivel acabado, ganar como ganado. */
                if (g_LevelFlags & LVL_RELOAD) {
                    Level_Exit(EXIT_ENDED);
                    g_LevelFlags |= LVL_QUIT;
                } else if (g_LevelFlags & LVL_WON) {
                    Level_Exit(EXIT_WON);
                    g_LevelFlags |= LVL_QUIT;
                }
                g_PortLvPhase = LV_LEVEL;
                break;
            }
            InitLevel();
            FrameEnd_Stub();
            AnnounceMatchStart();
            g_PortLvPhase = LV_LIFE;
            break;
        case LV_LIFE:
            if (g_LevelFlags & (LVL_EXITS | LVL_WON)) {
                g_PortLvPhase = LV_LOAD;
                break;
            }
            if (g_LevelFlags & LVL_RESPAWN) {
                Level_Respawn();
            } else {
                InitNewLife();
            }
            g_PortLvPhase = LV_FRAME;
            break;
        case LV_FRAME:
            if (g_LevelFlags & (LVL_EXITS | LVL_RESPAWN | LVL_WON)) {
                g_PortLvPhase = LV_LIFE;
                break;
            }
            if (Pause_Update() == 0) {
                MainLoop_Head();
                g_PortLvPhase = LV_SYNC;
            } else {
                Sound_Update();
            }
            break;
        case LV_SYNC:
            if (Frame_SyncStep()) {
                return 1;
            }
            MainLoop_Tail();
            if (g_LevelFlags & (LVL_EXITS | LVL_WON)) {
                MsgSys_ProcessPendingMessages();
            }
            g_PortLvPhase = LV_FRAME;
            break;
        }
    }
}
