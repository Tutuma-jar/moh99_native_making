/* Contexto de dibujo, búferes y sincronización del fotograma. */
#include "game.h"
#ifdef PORT
#include "port_draw.h"
#endif

s32 InitGeom();
s32 SetGeomOffset();
void Frame_Flush(void);
void Frame_Begin(Obj *obj, s32 a);
extern s32 g_FrameDrawn;
extern s32 g_FlushUnused;
extern u8 *g_PrimFrameStart;
extern s32 g_WaitDrawSync;
extern s32 g_ScreenNoDfe;
extern s32 g_PrimMaxUsed;
extern s32 g_DrawSyncSpins;

/* Pone el área visible del contexto de dibujo (viewW × viewH = 0x21C × 0xF0). */
void DrawCtx_SetViewSize(DrawCtx *ctx, s32 *pWidth, s32 *pHeight) {
    ctx->viewW = 0x21C;
    ctx->viewH = 0xF0;
}

/* Entornos de dibujo y de pantalla de los dos fotogramas: el fotograma que dibuja en (0, 0) muestra (x, y), y al revés. */
void DrawCtx_SetEnvs(DrawCtx *ctx, s32 x, s32 y) {
    SetDefDrawEnv(ctx->drawEnv, 0, 0, ctx->width, ctx->height);
    SetDefDrawEnv(ctx->drawEnv[1], x, y, ctx->width, ctx->height);
    ctx->drawEnv[0][0].dtd = 0;
    ctx->drawEnv[1][0].dtd = 0;
    if (g_ScreenNoDfe != 0) {
        ctx->drawEnv[0][0].dfe = 0;
        ctx->drawEnv[1][0].dfe = 0;
    } else {
        ctx->drawEnv[0][0].dfe = 1;
        ctx->drawEnv[1][0].dfe = 1;
    }
    SetDefDispEnv(ctx->dispEnv, x, y, ctx->width, ctx->height);
    SetDefDispEnv(&ctx->dispEnv[1], 0, 0, ctx->width, ctx->height);
    DrawSync(0);
    SetDispMask(1);
}

INCLUDE_RODATA("asm/level/nonmatchings/display", s_Rule);
INCLUDE_RODATA("asm/level/nonmatchings/display", s_InitializeDisplay);
INCLUDE_RODATA("asm/level/nonmatchings/display", s_InitGeom);

extern char s_Rule[];
extern char s_InitializeDisplay[];
extern char s_InitGeom[];

/* Arranque de la pantalla: entornos de dibujo, InitGeom y proyección. */
void InitDisplay(DrawCtx *ctx, s32 w, s32 h, s32 proj) {
    s32 x;
    s32 y;

    printf(s_Rule);
    printf(s_InitializeDisplay);
    ctx->projDist = proj;
    ctx->width = w;
    ctx->height = h;
    DrawCtx_SetViewSize(ctx, &w, &h);
    printf(s_InitGeom);
    y = 0;
    InitGeom();
    SetGeomOffset(ctx->width / 2, ctx->height / 2);
    SetGeomScreen(ctx->projDist);
    /* Con 480 líneas (entrelazado), el segundo búfer al lado del primero si cabe (hasta 320 de ancho) o en el mismo
       sitio; si no, uno encima del otro. */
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

/* Monta el fotograma: Frame_Begin con la cámara, cielo, textos, la pasada de objetos (Obj_DrawAll) y el HUD, y lo manda a dibujar (Frame_Flush). */
void DrawFrame(void) {
    Frame_Begin(g_pCameraObj, 0);
#ifdef PORT
    port_draw_tag(PORT_DRAW_SKY, NULL);
#endif
    if (g_pScene->stars != 0) {
        Sky_DrawStars(&g_DrawCtx);
    }
    if (g_pScene->skyR != 0 || g_pScene->skyB != 0 || g_pScene->skyG != 0) {
        Sky_DrawGradient(&g_DrawCtx);
    }
#ifdef PORT
    port_draw_tag(PORT_DRAW_NONE, NULL);
#endif
    PauseSprites_Link();
    Text_Draw(g_DrawCtx.ot, g_DrawCtx.bufIdx, 0);
    Obj_DrawAll(&g_DrawCtx, g_pObjectList);
    Player_DrawHud(g_pPlayerObj, &g_DrawCtx);
    Frame_Flush();
    g_FrameDrawn = 1;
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

/* Espera al fotograma anterior y manda a dibujar la tabla de ordenación que se acaba de montar (desde su última entrada). */
void Frame_Flush(void) {
    DrawCtx *ctx;

    Frame_Wait();
    ctx = &g_DrawCtx;
    if (ctx->frame == 0) {
        DrawOTag(&ctx->ots[1][0x1FF]);
    } else {
        DrawOTag(&ctx->ots[0][0x1FF]);
    }
    g_FlushUnused = 0;
}

/* Prepara el fotograma de la cámara `obj`: proyección con el zoom del jugador, copia de su vista a g_DrawCtx.cam, tabla de ordenación limpia y cambio de búfer de primitivas. */
void Frame_Begin(Obj *obj, s32 a) {
    DrawCtx *ctx;
    u32 *ot;

    SetGeomScreen(g_DrawCtx.projDist = ((PlayerCtl *) g_pPlayerObj->ctl)->zoom);
    g_DrawCtx.cam = ((CameraCtl *) obj->ctl)->xform;
#ifdef PORT
    port_draw_camera(&g_DrawCtx.cam.m, g_DrawCtx.projDist);
#endif
    ctx = &g_DrawCtx;
    ot = ctx->ots[0];
    ctx->ot = ot + ctx->frame * 0x400;
    ClearOTagR(((s32) ctx->ot), 0x200);
    if (g_PrimMaxUsed < g_PrimNext - g_PrimFrameStart) {
        g_PrimMaxUsed = g_PrimNext - g_PrimFrameStart;
    }
    ctx->bufIdx = ctx->bufIdx == 0;
    Prim_SelectBuffer(ctx->bufIdx);
    g_PrimFrameStart = g_PrimNext;
}
