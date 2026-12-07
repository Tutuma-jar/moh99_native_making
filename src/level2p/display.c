/* Contexto de dibujo, búferes y sincronización del fotograma. */
#include "game.h"

void Frame_Begin(void *vp, s32 a);

s32 InitGeom();
s32 SetGeomOffset();
void Frame_DrawView2(void);
extern s32 g_DrawFrameUnused;
extern s32 g_DrawPending;
extern s32 g_View2Drawn;
extern u8 *g_PrimAtFrameStart;
extern s32 g_WaitDrawSync;
extern s32 g_ScreenNoDfe;
extern s32 g_MaxPrimBytes;
extern s32 g_DrawSyncSpins;
extern POLY_F4 g_SplitLine[];

/* Pone el área visible del contexto de dibujo (viewW × viewH = 0x21C × 0x78: media pantalla) y dobla
   `*pHeight`, la altura de InitDisplay (que ya no la lee). */
void DrawCtx_SetViewSize(DrawCtx *ctx, s32 *pWidth, s32 *pHeight) {
    ctx->viewW = 0x21C;
    ctx->viewH = 0x78;
#ifdef PORT
    if (port_fullview()) {
        ctx->viewH = 0xF0;
    }
#endif
    *pHeight *= 2;
}

/* Entornos de dibujo de las dos vistas de cada fotograma (la segunda, 0x78 más abajo; sin tramado y con dfe salvo
   g_ScreenNoDfe) y de pantalla: el búfer que se dibuja en (0, 0) se muestra en (x, y) y al revés. Enciende la pantalla
   e instala Frame_DrawView2 como callback de DrawSync. */
void DrawCtx_SetEnvs(DrawCtx *ctx, s32 x, s32 y) {
    SetDefDrawEnv(ctx->drawEnv, 0, 0, ctx->width, ctx->height);
    SetDefDrawEnv(ctx->drawEnv[1], x, y, ctx->width, ctx->height);
    SetDefDrawEnv(&ctx->drawEnv[0][1], 0, 0x78, ctx->width, ctx->height);
    SetDefDrawEnv(&ctx->drawEnv[1][1], x, y + 0x78, ctx->width, ctx->height);
    ctx->drawEnv[0][0].dtd = 0;
    ctx->drawEnv[1][0].dtd = 0;
    ctx->drawEnv[0][1].dtd = 0;
    ctx->drawEnv[1][1].dtd = 0;
    if (g_ScreenNoDfe != 0) {
        ctx->drawEnv[0][0].dfe = 0;
        ctx->drawEnv[1][0].dfe = 0;
        ctx->drawEnv[0][1].dfe = 0;
        ctx->drawEnv[1][1].dfe = 0;
    } else {
        ctx->drawEnv[0][0].dfe = 1;
        ctx->drawEnv[1][0].dfe = 1;
        ctx->drawEnv[0][1].dfe = 1;
        ctx->drawEnv[1][1].dfe = 1;
    }
    SetDefDispEnv(ctx->dispEnv, x, y, ctx->width, ctx->height);
    SetDefDispEnv(&ctx->dispEnv[1], 0, 0, ctx->width, ctx->height);
#ifdef PORT
    /* Pantalla propia: sin doble búfer (en el PC la GPU dibuja en el acto y la ventana se pinta en el VSync, con las dos
       vistas acabadas); cada vista ocupa su pantalla, la del jugador 1 en (0, 0) y la del 2 en (0, 240). La pantalla
       queda en (0, 0) y el motor enseña la de su jugador (gfx.rs). */
    if (port_fullview()) {
        s32 f;

        for (f = 0; f < 2; f++) {
            SetDefDrawEnv(&ctx->drawEnv[f][0], 0, 0, ctx->width, ctx->height);
            SetDefDrawEnv(&ctx->drawEnv[f][1], 0, ctx->height, ctx->width, ctx->height);
            ctx->drawEnv[f][0].dtd = ctx->drawEnv[f][1].dtd = 0;
            ctx->drawEnv[f][0].dfe = ctx->drawEnv[f][1].dfe = g_ScreenNoDfe == 0;
            SetDefDispEnv(&ctx->dispEnv[f], 0, 0, ctx->width, ctx->height);
        }
        port_fullview_shown();
    }
#endif
    DrawSync(0);
    SetDispMask(1);
    EnterCriticalSection();
    DrawSyncCallback(Frame_DrawView2);
    ExitCriticalSection();
}

INCLUDE_RODATA("asm/level2p/nonmatchings/display", s_Rule);

extern char s_Rule[];

INCLUDE_RODATA("asm/level2p/nonmatchings/display", s_InitializeDisplay);

extern char s_InitializeDisplay[];

INCLUDE_RODATA("asm/level2p/nonmatchings/display", s_InitGeom);

extern char s_InitGeom[];

/* Arranque de la pantalla: entornos de dibujo, InitGeom y proyección. */
void InitDisplay(DrawCtx *ctx, s32 w, s32 h, s32 proj) {
    s32 x;
    s32 y;

    printf(s_Rule);
    printf(s_InitializeDisplay);
    ctx->projDist = proj;
    {
        s32 a = w;
        ctx->width = a;
        ctx->height = h;
    }
    DrawCtx_SetViewSize(ctx, &w, &h);
    printf(s_InitGeom);
    y = 0;
    InitGeom();
    SetGeomOffset(ctx->width / 2, ctx->height / 2);
    SetGeomScreen(ctx->projDist);
    if (ctx->height == 0x1E0) {
        x = ctx->width;
        if (x > 0x140 || g_ScreenNoDfe != 0) {
            x = 0;
        }
    } else {
        x = 0;
        y = 0xF0;
    }
    DrawCtx_SetEnvs(ctx, x, y);
    g_DrawCtx.bufIdx = 0;
    g_DrawCtx.frame = 0;
    g_LastVSync = VSync(-1);
}

/* La franja que separa las dos vistas de la pantalla partida (un POLY_F4 por vista en g_SplitLine: en LEVEL2P `bufIdx` es la vista); `view` es la vista. */
void DrawSplitLine(DrawCtx *ctx, s32 view) {
    POLY_F4 *prim;
    s16 y;

    if (g_Paused != 0) {
        return;
    }
#ifdef PORT
    if (port_fullview()) {
        return;
    }
#endif
    prim = &g_SplitLine[ctx->bufIdx];
    setPolyF4(prim);
    setRGB0(prim, 0x1E, 0x1E, 0x22);
    switch (view) {
    case 0:
        y = 0x78;
        setXY4(prim, 0, 0x76, 0x200, 0x76, 0, y, 0x200, y);
        break;
    case 1:
        y = 2;
        setXY4(prim, 0, 0, 0x200, 0, 0, y, 0x200, y);
        break;
    default:
        return;
    }
    addPrim(ctx->ot, prim);
}

/* Monta el fotograma de las dos vistas (sin cielo): primero acaba de mandar la vista 2 del anterior; luego, por cada
   jugador, Frame_Begin con su cámara, línea de separación, radar, textos (el marcador entre ellos), la pasada de
   objetos (Obj_DrawAll) y el HUD (paneles de la pausa e icono del arma). La vista 1 sale con Frame_Flush; la 2, con
   Frame_DrawView2 cuando la GPU acaba la 1. */
#ifdef PORT
/* En el PC, DrawFrame se parte donde Frame_Flush espera a los dos VSync (Frame_Sync): DrawFrame_Head llega hasta ahí
   y DrawFrame_Tail sigue desde ahí. Así el motor puede llevar el bucle (main_loop.c, Level2P_Step) y hacer los VSync
   entre las dos mitades, sin que el juego se quede esperando dentro de su pila. */
void DrawFrame_Head(void) {
#else
void DrawFrame(void) {
#endif
    /* La vista del jugador 2 del fotograma anterior se manda a la GPU en cuanto acaba la del 1 (Frame_DrawView2),
       mientras aquí se prepara el siguiente. */
    if (g_View2Drawn == 0) {
        if (g_DrawPending != 0) {
            if (DrawSync(1) == 0) {
                Frame_DrawView2();
                while (DrawSync(1) != 0);
            } else {
                g_DrawPending = 0;
                g_View2Drawn = 1;
                while (DrawSync(1) != 0);
                g_DrawPending = 1;
                g_View2Drawn = 0;
                Frame_DrawView2();
                while (DrawSync(1) != 0);
            }
        } else {
            while (DrawSync(1) != 0);
        }
    }
    /* Vista del jugador 1 (mitad de arriba): escena, línea de separación, radar, textos, objetos y HUD. */
    Frame_Begin(g_pCameraObj, 0);
    DrawSplitLine(&g_DrawCtx, 0);
    Radar_Draw(g_pPlayerObj);
    PauseSprites_Link();
    Text_Draw(g_DrawCtx.ot, g_DrawCtx.bufIdx, 0);
    Obj_DrawAll(&g_DrawCtx, g_pObjectList);
    Player_DrawHud(g_pPlayerObj, &g_DrawCtx);
#ifdef PORT
    /* Frame_Flush → Frame_Wait, hasta Frame_Sync. */
    if (g_WaitDrawSync != 0) {
        while (DrawSync(1) != 0) {
            g_DrawSyncSpins++;
        }
    }
}

void Frame_FlushOT(void);

/* Lo que sigue a Frame_Sync: el resto de Frame_Flush (manda la vista 1) y la vista 2. */
void DrawFrame_Tail(void) {
    Frame_FlushOT();
#else
    Frame_Flush();
#endif
    g_DrawFrameUnused = 1;
    /* Vista del jugador 2, con la distancia de visión del 1; si la GPU ya está libre, se manda enseguida. */
    ((CameraCtl *) g_pCameraObj2->ctl)->viewDist = ((CameraCtl *) g_pCameraObj->ctl)->viewDist;
    Frame_Begin(g_pCameraObj2, 1);
    DrawSplitLine(&g_DrawCtx, 1);
    Radar_Draw(g_pPlayerObj2);
    PauseSprites_Link();
    Text_Draw(g_DrawCtx.ot, g_DrawCtx.bufIdx, 1);
    Obj_DrawAll(&g_DrawCtx, g_pObjectList);
    Player_DrawHud(g_pPlayerObj2, &g_DrawCtx);
    SetGeomScreen(0x190);
    if (DrawSync(1) == 0) {
        g_View2Drawn = 0;
        g_DrawPending = 1;
        Frame_DrawView2();
        return;
    }
    g_View2Drawn = 0;
    g_DrawPending = 1;
}

/* Espera a que la GPU acabe lo que tenía en cola (DrawSync) y sincroniza con el barrido (Frame_Sync). */
void Frame_Wait(void) {
    if (g_WaitDrawSync != 0) {
        while (DrawSync(1) != 0) {
            g_DrawSyncSpins++;
        }
    }
    Frame_Sync();
}

/* Espera al fotograma anterior y manda a dibujar la mitad de la tabla de ordenación de la vista 1 que se acaba de
   montar (desde su última entrada). */
#ifdef PORT
void Frame_FlushOT(void);

void Frame_Flush(void) {
    Frame_Wait();
    Frame_FlushOT();
}

/* DrawFrame entero, de un tirón (con los VSync dentro de Frame_Sync), por si algo lo llama fuera de Level2P_Step. */
void DrawFrame(void) {
    DrawFrame_Head();
    Frame_Sync();
    DrawFrame_Tail();
}

/* La segunda mitad de Frame_Flush: manda a dibujar la tabla de la vista 1. */
void Frame_FlushOT(void) {
    u32 *ot;

#else
void Frame_Flush(void) {
    u32 *ot;

    Frame_Wait();
#endif
    if (g_DrawCtx.frame == 0) {
        ot = &g_DrawCtx.ots[1][0x1FF];
    } else {
        ot = &g_DrawCtx.ots[0][0x1FF];
    }
    DrawOTag(ot);
}

/* Prepara la vista `a` (0, la de arriba; 1, la de abajo) con la cámara `vp`: proyección con el zoom del jugador al que
   sigue (g_pViewPlayer; la cámara queda en g_pDrawCamera), copia de su vista a g_DrawCtx.cam, su mitad de la tabla de
   ordenación limpia y la mitad `a` de g_PrimPool (en LEVEL2P cada vista tiene la suya). */
void Frame_Begin(void *vp, s32 a) {
    Obj *p = vp;
    Obj *o;
    DrawCtx *ctx;
    u32 *t;
    s32 zoom;
    s32 hTarget = ((CameraCtl *) p->ctl)->hTarget;

    g_pDrawCamera = p;
    o = inl_ObjFromHandle(hTarget);
    zoom = ((PlayerCtl *) o->ctl)->zoom;
    g_pViewPlayer = o;
    SetGeomScreen(g_DrawCtx.projDist = zoom);
    g_DrawCtx.cam = ((CameraCtl *) p->ctl)->xform;
    ctx = &g_DrawCtx;
    { u8 *b; s32 sh = a << 11; b = (u8 *) ctx->ots; t = (u32 *) (b + sh); }
    ctx->ot = (u32 *) ((ctx->frame << 12) + (s32) t);
    ClearOTagR(((s32) ctx->ot), 0x200);
    if (g_MaxPrimBytes < g_PrimNext - g_PrimAtFrameStart) {
        g_MaxPrimBytes = g_PrimNext - g_PrimAtFrameStart;
    }
    ctx->bufIdx = a;
    Prim_SelectBuffer(a);
    g_PrimAtFrameStart = g_PrimNext;
}

/* Callback de DrawSync: si hay una segunda vista pendiente, pone su DRAWENV (drawEnv[frame][1]) y manda a dibujar su mitad de la tabla de ordenación.
 * Accesos por KSEG0; direcciones en registros fijos y barrera vacía (research S29). */
void Frame_DrawView2(void) {
    MATCH_REG(u32, p_, "$5") = (u32)&g_DrawPending;
    MATCH_REG(u32, d_, "$3") = (u32)&g_View2Drawn;
    MATCH_REG(u32, b_, "$4") = (u32)(&g_DrawCtx);
#ifdef PORT
    u32 k = 0; /* en el PC no hay KSEG0 */
#else
    u32 k = 0x80000000;
#endif
    s32 *pend;
    s32 *done;
    DrawCtx *ctx;

    MATCH_OPAQUE3(p_, d_, b_);
    pend = (s32 *)(p_ | k);
    done = (s32 *)(d_ | k);
    ctx = (DrawCtx *) (b_ | k);
    if (*pend != 0) {
        *pend = 0;
        PutDrawEnv(&ctx->drawEnv[ctx->frame][1]);
        DrawOTag(&ctx->ots[ctx->frame][0x3FF]);
        *done = 1;
    }
}

ASM_PAD(1);
