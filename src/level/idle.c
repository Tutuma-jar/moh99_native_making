/* Tareas de relleno mientras se espera al VSync. */
#include "game.h"

/* Banderas que también lee la interrupción de VSync (Frame_VSyncCallback; research E4). */
extern volatile s32 g_WaitingVSync;
extern volatile s32 g_DispSwapped;
extern s32 g_IdleStepTurn;
extern s32 g_IdleWorkTurn;
extern s32 g_VSyncHalf;

/* Trabajo de relleno mientras se espera al VSync, por turnos: un mensaje; un mensaje y una entidad de la cola; y un
   mensaje, borrar los objetos marcados, otro mensaje y un paso de la carga de compartimentos (el caso 2 sigue en el 3
   y vuelve al turno 0: el 3 no llega a darse solo). */
void Frame_IdleStep(void) {
    switch (g_IdleStepTurn) {                           /* irregular */
    case 0:
        MsgSys_ProcessNextMessage();
        break;
    case 1:
        MsgSys_ProcessNextMessage();
        SpawnQueue_Step();
        break;
    case 2:
        MsgSys_ProcessNextMessage();
        Handle_DeleteMarked();
        /* fallthrough */
    case 3:
        MsgSys_ProcessNextMessage();
        CompStream_Step();
        /* fallthrough */
    default:
        g_IdleStepTurn = -1;
        break;
    }
    g_IdleStepTurn += 1;
}

/* Trabajo de relleno mientras el VSync no ha llegado, por turnos: todos los mensajes pendientes, todas las entidades de
   la cola que se puedan crear (SpawnQueue_Flush), Frame_IdleStep y una vuelta sin nada. */
void Frame_IdleWork(void) {
    switch (g_IdleWorkTurn) {                           /* irregular */
    case 0:
        MsgSys_ProcessPendingMessages();
        break;
    case 1:
        SpawnQueue_Flush();
        break;
    case 2:
        Frame_IdleStep();
        break;
    default:
        g_IdleWorkTurn = -1;
        break;
    }
    g_IdleWorkTurn += 1;
}

/* Espera al VSync despachando mensajes mientras tanto (Frame_IdleStep, Frame_IdleWork), calcula los fotogramas saltados y cambia de fotograma (PutDispEnv, PutDrawEnv). */
s32 Frame_Sync(void) {
    DrawCtx *ctx;
    s32 steps;
    s32 half;
    s32 now;

    g_DispSwapped = 0;
    g_WaitingVSync = 1;
    Frame_IdleStep();
    now = VSync(-1);
    /* Espera a que pasen dos VSyncs desde el fotograma anterior (el juego va a 30 Hz), haciendo trabajo de fondo
       mientras tanto. */
    if (g_LastVSync == now) {
        for (; g_LastVSync == now; now = VSync(-1)) {
            Frame_IdleWork();
        }
        for (; g_LastVSync == (now - 1); now = VSync(-1)) {
            Frame_IdleStep();
        }
    } else if (g_LastVSync == (now - 1)) {
        for (; g_LastVSync == (now - 1); now = VSync(-1)) {
            Frame_IdleStep();
        }
    }
    /* Fotogramas de juego que tocan (VSyncs entre dos, alternando el redondeo): los que sobran de uno quedan en
       g_FramesBehind para que MainLoop se ponga al día. */
    steps = ((now - g_LastVSync) + (half = 1 - g_VSyncHalf)) >> 1;
    g_VSyncHalf = half;
    if (steps > 0) {
        g_FramesBehind = steps - 1;
    } else {
        g_FramesBehind = 0;
    }
    g_WaitingVSync = 0;
    /* Si la interrupción no cambió ya de búfer de pantalla, se cambia aquí; después, el entorno de dibujo del nuevo. */
    if (g_DispSwapped == 0) {
        u32 nextFrame;

        g_DispSwapped = 1;
        nextFrame = g_DrawCtx.frame < 1U;
        g_DrawCtx.frame = nextFrame;
        PutDispEnv(nextFrame + g_DrawCtx.dispEnv, &g_DrawCtx);
    }
    ctx = &g_DrawCtx;
    {
        s32 off = ctx->frame * sizeof(ctx->drawEnv[0]);
        u8 *envs = (u8 *) ctx->drawEnv;

        PutDrawEnv(envs + off);
    }
    g_LastVSync = now;
    return now;
}

#ifdef PORT
/* Motor (port/crates/moh/src/psx/sys.rs): una mirada al contador de VSync como VSync(-1), pero sin hacer el VSync
   cuando toca (devuelve 1 y lo hace el motor cuando el juego le devuelve el control); y la cuenta sin mirar. */
s32 port_vsync_poll(void);
s32 port_vsync_count(void);

/* El estado de Frame_SyncStep vive en el motor (step.rs), como la fase de Level2P_Step: [1] la etapa y [2] la cuenta
   de VSync que va viendo (el `now` de Frame_Sync). */
s32 *port_step_state(void);
#define s_SyncStage (port_step_state()[1])
#define s_SyncNow (port_step_state()[2])

/* Frame_Sync por pasos, para que el motor lleve el bucle: hace lo mismo y en el mismo orden, pero donde a Frame_Sync
   le llegaría un VSync dentro de VSync(-1), devuelve 1; el motor hace el VSync y la vuelve a llamar, y sigue donde
   iba. Devuelve 0 cuando acaba, como Frame_Sync. */
s32 Frame_SyncStep(void) {
    enum { BEGIN, FIRST, IDLE_WORK, IDLE_WORK_NOW, IDLE_STEP, IDLE_STEP_NOW };

    for (;;) {
        switch (s_SyncStage) {
        case BEGIN:
            g_DispSwapped = 0;
            g_WaitingVSync = 1;
            Frame_IdleStep();
            s_SyncStage = FIRST;
            if (port_vsync_poll()) {
                return 1;
            }
            break;
        case FIRST:
            s_SyncNow = port_vsync_count();
            s_SyncStage = (g_LastVSync == s_SyncNow) ? IDLE_WORK : IDLE_STEP;
            break;
        case IDLE_WORK: /* el primer bucle: g_LastVSync == now */
            Frame_IdleWork();
            s_SyncStage = IDLE_WORK_NOW;
            if (port_vsync_poll()) {
                return 1;
            }
            break;
        case IDLE_WORK_NOW:
            s_SyncNow = port_vsync_count();
            s_SyncStage = (g_LastVSync == s_SyncNow) ? IDLE_WORK : IDLE_STEP;
            break;
        case IDLE_STEP: /* el segundo: g_LastVSync == now - 1 */
            if (g_LastVSync != (s_SyncNow - 1)) {
                s32 steps;
                s32 half;
                DrawCtx *ctx;

                /* El final de Frame_Sync, igual. */
                steps = ((s_SyncNow - g_LastVSync) + (half = 1 - g_VSyncHalf)) >> 1;
                g_VSyncHalf = half;
                if (steps > 0) {
                    g_FramesBehind = steps - 1;
                } else {
                    g_FramesBehind = 0;
                }
                g_WaitingVSync = 0;
                if (g_DispSwapped == 0) {
                    u32 nextFrame;

                    g_DispSwapped = 1;
                    nextFrame = g_DrawCtx.frame < 1U;
                    g_DrawCtx.frame = nextFrame;
                    PutDispEnv(nextFrame + g_DrawCtx.dispEnv, &g_DrawCtx);
                }
                ctx = &g_DrawCtx;
                PutDrawEnv((u8 *) ctx->drawEnv + ctx->frame * sizeof(ctx->drawEnv[0]));
                g_LastVSync = s_SyncNow;
                s_SyncStage = BEGIN;
                return 0;
            }
            Frame_IdleStep();
            s_SyncStage = IDLE_STEP_NOW;
            if (port_vsync_poll()) {
                return 1;
            }
            break;
        case IDLE_STEP_NOW:
            s_SyncNow = port_vsync_count();
            s_SyncStage = IDLE_STEP;
            break;
        }
    }
}
#endif

/* Callback de VSync: cuenta VSync (g_VSyncTicks) y, si hay un cuadro listo, cambia de búfer de pantalla. Todas
 * las direcciones pasan por KSEG0 (`| 0x80000000`). Las direcciones en registros fijos y las barreras
 * colocan las cargas como el original (research S29). */
void Frame_VSyncCallback(void) {
    MATCH_REG(u32, a_, "$4") = (u32)&g_WaitingVSync;
    u32 base_ = (u32)(&g_DrawCtx);
#ifdef PORT
    u32 k = 0; /* en el PC no hay KSEG0 */
#else
    u32 k = 0x80000000;
#endif
    s32 *a;
    s32 *cnt;
    s32 *b;
    DrawCtx *ctx;
    s32 va;
    s32 t;

    MATCH_OPAQUE2(a_, base_);
    a = (s32 *)(a_ | k);
    MATCH_OPAQUE(a);
    cnt = (s32 *)((u32)(&g_VSyncTicks) | k);
    t = 0;
    (*cnt)++;
    b = (s32 *)((u32)&g_DispSwapped | k);
    va = *a;
    ctx = (DrawCtx *) (base_ | k);
    {
        s32 *p = b;

        MATCH_OPAQUE_DEP(p, va);
        if (*p == 0) {
            t = va & 1;
        }
    }
    if (t != 0) {
        *b = 1;
        *a = 0;
        ctx->frame = ctx->frame == 0;
        PutDispEnv(&ctx->dispEnv[ctx->frame]);
    }
}
