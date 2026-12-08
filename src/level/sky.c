/* Luna, estrellas y degradado del cielo. */
#include "game.h"

void ClearOTag(void *, s32);
void AddPrim(void *, void *);
extern s32 g_MoonOn;
extern u8 g_StarPalette[];
extern u8 g_StarTwinkle;
extern s32 g_SkyFrame;
extern s32 g_StarsBuf;
extern SVECTOR g_StarPos[];
extern CVECTOR g_StarColors[];
extern u8 g_SkyColR;
extern u8 g_SkyColG;
extern u8 g_SkyColB;
extern u8 g_SkyHalfR;
extern u8 g_SkyLowBands;
extern u16 g_LightningTimer;
extern u8 g_LightningLevel;
extern u8 g_SkyHalfG;
extern u8 g_SkyHalfB;
extern SVECTOR g_MoonPos;
extern SVECTOR g_MoonRight;
extern SVECTOR g_MoonDown;
extern POLY_FT4 g_MoonPrims[];

extern POLY_G4 g_SkyBands[];

/* Prepara los dos POLY_FT4 de la luna (uno por búfer), con el tamaño según su z (distancia): alto z·32/200 y ancho 2/3
 * de eso. */
void Moon_InitPrims(void) {
    s32 d = (g_MoonPos.vz << 5) / 200;
    s32 i = 0;

    for (; i < 2; i++) {
        setPolyFT4(&g_MoonPrims[i]);
        g_MoonPrims[i].tpage = getTPage(0, 0, 0x3C0, 0);
        g_MoonPrims[i].clut = getClut(0x3F0, 0xFE);
        setUV4(&g_MoonPrims[i], 0xC0, 0x60, 0xDF, 0x60, 0xC0, 0x7F, 0xDF, 0x7F);
        setRGB0(&g_MoonPrims[i], 0x80, 0x80, 0x80);
    }
    setVector(&g_MoonRight, g_MoonPos.vx + ((d * 0xAAB) >> 0xC), g_MoonPos.vy, g_MoonPos.vz);
    setVector(&g_MoonDown, g_MoonPos.vx, g_MoonPos.vy + d, g_MoonPos.vz);
}

#ifndef LEVEL2P
/* Proyecta la luna y la enlaza al fondo de la tabla de ordenación. */
void Moon_Draw(DrawCtx *unused, s32 bufIdx, void *ot) {
    s32 flag;
    POLY_FT4 *prim;

#ifdef PORT
    gte_ldv3(&g_MoonPos, &g_MoonRight, &g_MoonDown);
#else
    __asm__ volatile(GTE_INSNS("la $9, g_MoonPos\n\tla $10, g_MoonRight\n\tla $11, g_MoonDown\n\t"
                               "lwc2 $0, 0($9)\n\tlwc2 $1, 4($9)\n\tlwc2 $2, 0($10)\n\tlwc2 $3, 4($10)\n\t"
                               "lwc2 $4, 0($11)\n\tlwc2 $5, 4($11)")
                     : : : "$9", "$10", "$11");
#endif
    gte_rtpt();
    gte_getflg_n(flag);
    if (flag < 0) {
        return;
    }
    gte_stsxy3(&g_MoonPrims[bufIdx].x0, &g_MoonPrims[bufIdx].x1, &g_MoonPrims[bufIdx].x2);
    prim = &g_MoonPrims[bufIdx];
    prim->x2 = prim->x0;
    prim->y1 = prim->y0;
    prim->x3 = prim->x1;
    prim->y3 = prim->y2;
    addPrim(ot + 0x7F8, prim);
}

/* Dibuja las estrellas (y la luna) con la matriz de vista sin traslación; una sola vez por búfer. */
void Sky_DrawStars(DrawCtx *ctx) {
    MATRIX m;
    TILE_1 *end;
    s32 buf;
    SVECTOR *pos;
    u32 *ot;
    TILE_1 *prim;
    TILE_1 *head;
    TILE_1 *pkt;
    s32 i;
    s32 cnt;
    s32 flag;
    u8 r;
    u8 g;
    MATRIX *cam;

    buf = ctx->bufIdx;
    if (g_StarsBuf == buf) {
        return;
    }
    cnt = 0;
    pos = g_StarPos;
    ot = ctx->ot;
    cam = &g_DrawCtx.cam.m;
    prim = Prim_Begin(buf, &end);
    head = prim;
    g_StarsBuf = buf;
    inl_PushMatrix();
    m.t[0] = 0;
    m.t[1] = 0;
    m.t[2] = 0;
    gte_SetRotMatrix(cam);
    gte_SetTransMatrix(&m);
    /* Sin sitio para las 255 estrellas no se dibujan; el original sale sin sacar la matriz guardada (deja una
       entrada de más en g_GteSaveStack). */
    if (end < prim + 0xFF) {
        return;
    }
    i = 0;
    pkt = prim;
    WHILE(i < 0xFF) {
        gte_ldv0(pos);
        gte_rtps();
        gte_getflg(flag);
        /* Solo las que caen en pantalla: tres de cada cuatro algo más oscuras al azar (parpadeo). */
        if (!(flag & (GTE_FLAG_IR1 | GTE_FLAG_IR2 | GTE_FLAG_SX | GTE_FLAG_SY))) {
            u8 b;

            g_StarTwinkle = (g_StarTwinkle + 1) & 7;
            setTile1(prim);
            r = g_StarColors[i].r;
            g = g_StarColors[i].g;
            b = g_StarColors[i].b;
            if (rand() & 3) {
                if (r > 0x20) {
                    r -= 0x20;
                }
                if (g > 0x20) {
                    g -= 0x20;
                }
                if (b > 0x20) {
                    b -= 0x20;
                }
            }
            gte_stsxy(&prim->x0);
            setRGB0(prim, r, g, b);
            /* Se agrupan de cinco en cinco en un solo paquete (un tag y la longitud sumada), al fondo de la tabla de
               orden. */
            if (cnt != 0) {
                s32 n = getlen(pkt) + 3;

                prim->tag = 0;
                setlen(pkt, n);
                if (cnt == 4) {
                    cnt = -1;
                    pkt += 5;
                    addPrim(ot + 0x1FF, head);
                    head += 5;
                }
            }
            cnt++;
            prim++;
        }
        pos++;
        i++;
    }
    if (cnt != 0) {
        addPrim(ot + 0x1FF, head);
    }
    Prim_End(prim);
    /* La luna, con la misma matriz. */
    if (g_MoonOn != 0) {
        Moon_Draw(ctx, buf, ot);
    }
    inl_PopMatrix();
}
#endif

/* Reparte las estrellas del cielo al azar por encima de la altura que da la escena. */
void Stars_Init(SVECTOR *pos, u16 n) {
    s32 i;
    u8 k = (rand() >> 12) & 7;
    u8 *starPalette = g_StarPalette;

    /* Cada estrella: su color son tres bytes desde g_StarPalette, pero el puntero avanza k bytes en cada estrella sin
       volver al principio (k en ciclo de 0 a 7 desde uno al azar; así en el original: `addu` acumulado). La tabla
       tiene 8 colores (24 bytes) y con las 255 de InitMoon el puntero llega a unos 890 bytes: casi todas las estrellas
       toman el color de g_StarPos, las coordenadas que este mismo bucle va escribiendo. Y un punto de la esfera de
       radio 0x6FFF a una altura al azar por encima de la que da la escena. */
    for (i = 0; i < n; i++) {
        s32 cos;
        s32 sin;
        s32 len;
        s16 y;
        s32 r;
        u16 a;

        starPalette += k;
        g_StarColors[i].r = starPalette[0];
        g_StarColors[i].g = starPalette[1];
        k = (k + 1) & 7;
        g_StarColors[i].b = starPalette[2];
        y = -((g_pScene->stars << 8) + ((u32)(rand() * 0x5FFF) >> 15));
        r = (0x6FFF - y) * (y + 0x6FFF);
        pos->vy = y;
        a = (rand() >> 3) & 0xFFFF;
        len = SquareRoot0(r);
        cos = rcos(a);
        sin = rsin(a);
        pos->vx = (len * cos) >> 12;
        pos->vz = (len * sin) >> 12;
        pos++;
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/sky", s_MoonYFmt);
INCLUDE_RODATA("asm/level/nonmatchings/sky", s_MoonZFmt);
INCLUDE_RODATA("asm/level/nonmatchings/sky", s_SceneNoMoon);

extern char s_MoonYFmt[];
extern char s_MoonZFmt[];
extern char s_SceneNoMoon[];

/* Coloca la luna con los valores de la escena (si los trae) y reparte las 255 estrellas (Stars_Init). */
void InitMoon(void) {
    SVECTOR *stars = g_StarPos;

    if (g_pScene->moonY != 0 || g_pScene->moonZ != 0) {
        printf(s_MoonYFmt, g_pScene->moonY, g_pScene->moonY);
        printf(s_MoonZFmt, g_pScene->moonZ, g_pScene->moonZ);
        setVector(&g_MoonPos, 0, g_pScene->moonY, g_pScene->moonZ);
        g_MoonOn = 1;
        Moon_InitPrims();
    } else {
        printf(s_SceneNoMoon);
    }
    Stars_Init(stars, 0xFF);
}

/* Prepara las 8 bandas (POLY_G4) del degradado del cielo de cada búfer, con el color de la escena. */
void Sky_InitGradient(void) {
    u8 g, b;
    POLY_G4 *prim = g_SkyBands;
    s32 j = 0;
    u8 skyR = g_pScene->skyR;

    /* El color de la escena y su mitad (para el degradado). */
    g_SkyColR = skyR;
    g = g_pScene->skyG;
    g_SkyColG = g;
    b = g_pScene->skyB;
    g_SkyHalfR = skyR >> 1;
    g_SkyHalfG = g >> 1;
    g_SkyColB = b;
    g_SkyHalfB = b >> 1;
    /* Ocho bandas de 30 de alto desde el borde de abajo (la primera, de 210 a 240) hasta arriba, a todo el ancho, en
       cada búfer; el color lo pone Sky_DrawGradient. */
#ifdef PORT
    port_gfx_plain(g_SkyBands, sizeof(POLY_G4) * 16);
#endif
    for (; j < 2; j++) {
        s16 y = 0xD2;
        s32 i = 0;

        for (; i < 8; i++) {
            prim->y0 = y;
            prim->y1 = y;
            setPolyG4(prim);
            prim->x0 = 0;
            prim->x1 = 0x200;
            prim->x2 = 0;
            prim->y2 = y + 0x1E;
            prim->x3 = 0x200;
            prim->y3 = y + 0x1E;
            y -= 0x1E;
            prim++;
        }
    }
}

/* Paso de color por banda: (cr, cg, cb) * k / 4096. */
#define SKY_STEP(cr, cg, cb, k) { \
        u32 c0 = cr; \
        u32 c1 = cg; \
        u32 c2 = cb; \
        c0 *= k; \
        c1 *= k; \
        c2 *= k; \
        dr = c0 >> 12; \
        dg = c1 >> 12; \
        db = c2 >> 12; \
    }

/* Degradado del cielo de una vista: ocho bandas, del negro al color del horizonte y de ahí al color de arriba; cuántas
 * quedan por debajo del horizonte depende de la inclinación de la cámara. En LEVEL2P nadie la llama (no hay
 * Sky_DrawGradient): su rama #ifdef LEVEL2P es código muerto. */
void Sky_FillGradient(s32 idx) {
    s32 i;
    u8 r, g, b;
    s16 v;
    s32 n;
    u8 dr = 0;
    u8 dg = dr;
    u8 db = dr;
    POLY_G4 *prim = g_SkyBands + idx * 8;

    /* Bandas por debajo del horizonte (`g_SkyLowBands`, de 0 a 7) según la inclinación de la mirada del jugador de
       esa vista. */
    {
#ifndef LEVEL2P
        s32 x = (s16) (((PlayerCtl *) g_pPlayerObj->ctl)->pitch >> 16) >> 2;
#else
        s32 x = (s16) (((PlayerCtl *) (idx == 1 ? g_pPlayerObj2 : g_pPlayerObj)->ctl)->pitch >> 16) >> 2;
#endif

        v = x;
        if (x > 0x7F) {
            v = 0x7F;
        }
        if (v < -0x7F) {
            v = -0x80;
        }
    }
    {
        s32 y = v;

        y++;
        y >>= 5;
        if (y >= 0) {
            y = 4 - y;
        } else {
            y = 3 - y;
        }
        g_SkyLowBands = y;
    }
#ifdef PORT
    /* Sin escalones: el horizonte sigue a la mirada de forma continua (en la consola saltaba de banda en banda cada
       32 unidades de inclinación) y cada borde de banda lleva el color que le toca en esa altura. */
    if (port_sky_smooth()) {
        s32 hq = 0x500 - (v + 1) * 8; /* el borde del horizonte, en 1/256 de banda */
        s32 k;
        u8 cr[9], cg[9], cb[9];

        if (hq < 0x100) {
            hq = 0x100;
        }
        if (hq > 0x800) {
            hq = 0x800;
        }
        for (k = 0; k <= 8; k++) {
            s32 e = k << 8;

            if (e <= hq) {
                cr[k] = g_SkyHalfR * e / hq;
                cg[k] = g_SkyHalfG * e / hq;
                cb[k] = g_SkyHalfB * e / hq;
            } else {
                cr[k] = g_SkyHalfR + (g_SkyColR - g_SkyHalfR) * (e - hq) / (0x800 - hq);
                cg[k] = g_SkyHalfG + (g_SkyColG - g_SkyHalfG) * (e - hq) / (0x800 - hq);
                cb[k] = g_SkyHalfB + (g_SkyColB - g_SkyHalfB) * (e - hq) / (0x800 - hq);
            }
        }
        for (k = 0; k < 8; k++) {
            setRGB0(prim, cr[k + 1], cg[k + 1], cb[k + 1]);
            setRGB1(prim, cr[k + 1], cg[k + 1], cb[k + 1]);
            setRGB2(prim, cr[k], cg[k], cb[k]);
            setRGB3(prim, cr[k], cg[k], cb[k]);
            prim++;
        }
        return;
    }
#endif
    r = 0;
    g = r;
    b = r;
    /* Por debajo: del negro al color del horizonte en `g_SkyLowBands + 1` pasos (los factores 0x249, 0x2AB, 0x333 y
       0x555 son 1/7, 1/6, 1/5 y 1/3). */
    if (g_SkyLowBands != 0) {
        switch (g_SkyLowBands) {
        case 7:
            dr = g_SkyHalfR >> 3;
            dg = g_SkyHalfG >> 3;
            db = g_SkyHalfB >> 3;
            break;
        case 6:
            SKY_STEP(g_SkyHalfR, g_SkyHalfG, g_SkyHalfB, 0x249);
            break;
        case 5:
            SKY_STEP(g_SkyHalfR, g_SkyHalfG, g_SkyHalfB, 0x2AB);
            break;
        case 4:
            SKY_STEP(g_SkyHalfR, g_SkyHalfG, g_SkyHalfB, 0x333);
            break;
        case 3:
            dr = g_SkyHalfR >> 2;
            dg = g_SkyHalfG >> 2;
            db = g_SkyHalfB >> 2;
            break;
        case 2:
            SKY_STEP(g_SkyHalfR, g_SkyHalfG, g_SkyHalfB, 0x555);
            break;
        case 1:
            dr = g_SkyHalfR >> 1;
            dg = g_SkyHalfG >> 1;
            db = g_SkyHalfB >> 1;
            break;
        }
        for (i = 0; i <= g_SkyLowBands; i++) {
            setRGB0(prim, r + dr, g + dg, b + db);
            setRGB1(prim, r + dr, g + dg, b + db);
            setRGB2(prim, r, g, b);
            setRGB3(prim, r, g, b);
            r += dr;
            g += dg;
            b += db;
            prim++;
        }
    }
    /* Por encima: del color del horizonte al de arriba en las bandas que quedan. */
    switch (g_SkyLowBands) {
    case 0:
        dr = (g_SkyColR - g_SkyHalfR) >> 3;
        dg = (g_SkyColG - g_SkyHalfG) >> 3;
        db = (g_SkyColB - g_SkyHalfB) >> 3;
        break;
    case 1:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x249);
        break;
    case 2:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x2AB);
        break;
    case 3:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x333);
        break;
    case 4:
        dr = (g_SkyColR - g_SkyHalfR) >> 2;
        dg = (g_SkyColG - g_SkyHalfG) >> 2;
        db = (g_SkyColB - g_SkyHalfB) >> 2;
        break;
    case 5:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x555);
        break;
    case 6:
        dr = (g_SkyColR - g_SkyHalfR) >> 1;
        dg = (g_SkyColG - g_SkyHalfG) >> 1;
        db = (g_SkyColB - g_SkyHalfB) >> 1;
        break;
    case 7:
        break;
    }
    r = g_SkyHalfR;
    g = g_SkyHalfG;
    b = g_SkyHalfB;
    n = 7 - g_SkyLowBands;
    for (i = 0; i < n; i++) {
        setRGB0(prim, r + dr, g + dg, b + db);
        setRGB1(prim, r + dr, g + dg, b + db);
        setRGB2(prim, r, g, b);
        setRGB3(prim, r, g, b);
        r += dr;
        g += dg;
        b += db;
        prim++;
    }
}

#ifndef LEVEL2P
/* Como Sky_FillGradient, con relámpagos: de vez en cuando la base de las bandas de abajo se pone blanca y se apaga
 * poco a poco, con el trueno al final. */
void Sky_FillGradientAlt(s32 idx) {
    s32 i;
    u8 r, g, b;
    u8 r0, g0, b0;
    s32 n;
    POLY_G4 *prim = g_SkyBands + idx * 8;
    u8 dr = 0;
    u8 dg = dr;
    u8 db = dr;
    s16 v = ((PlayerCtl *) g_pPlayerObj->ctl)->pitch >> 16;

    /* Relámpago: al azar (2 de cada 256 fotogramas) la base de las bandas de abajo, negra sin él, se pone blanca; tras
       6 fotogramas baja 0x10 por fotograma durante 14 y el trueno suena al final. */
    if (g_LightningTimer != 0) {
        if (g_LightningTimer-- < 0xF) {
            if (g_LightningTimer == 1) {
                Sound_Play(0, SND0_THUNDER, g_pPlayerObj, 0x8000, 0, 0x8000, 0x199A, 0, 0, 0, 0);
            }
            g_LightningLevel = g_LightningLevel > 0x10 ? g_LightningLevel - 0x10 : 0;
        }
        g0 = g_LightningLevel;
        r0 = g0;
        b0 = g0;
    } else if ((u8) rand() < 2) {
        g_LightningTimer = 0x14;
        g_LightningLevel = 0xFF;
        r0 = 0xFF;
        g0 = r0;
        b0 = r0;
    } else {
        r0 = 0;
        g0 = r0;
        b0 = r0;
    }
    /* Cuántas bandas van por debajo del horizonte según el cabeceo del jugador. */
    {
        s32 x = v >> 2;

        v = x;
        if (x > 0x7F) {
            v = 0x7F;
        }
        if (v < -0x7F) {
            v = -0x80;
        }
    }
    {
        s32 y = v;

        y++;
        y >>= 5;
        if (y >= 0) {
            y = 4 - y;
        } else {
            y = 3 - y;
        }
        g_SkyLowBands = y;
    }
    r = r0;
    g = g0;
    b = b0;
    /* Bandas de abajo: del color del relámpago (negro sin él) al del horizonte. */
    if (g_SkyLowBands != 0) {
        switch (g_SkyLowBands) {
        case 7:
            dr = (g_SkyHalfR - r0) >> 3;
            dg = (g_SkyHalfG - g0) >> 3;
            db = (g_SkyHalfB - b0) >> 3;
            break;
        case 6:
            SKY_STEP(g_SkyHalfR - r0, g_SkyHalfG - g0, g_SkyHalfB - b0, 0x249);
            break;
        case 5:
            SKY_STEP(g_SkyHalfR - r0, g_SkyHalfG - g0, g_SkyHalfB - b0, 0x2AB);
            break;
        case 4:
            SKY_STEP(g_SkyHalfR - r0, g_SkyHalfG - g0, g_SkyHalfB - b0, 0x333);
            break;
        case 3:
            dr = (g_SkyHalfR - r0) >> 2;
            dg = (g_SkyHalfG - g0) >> 2;
            db = (g_SkyHalfB - b0) >> 2;
            break;
        case 2:
            SKY_STEP(g_SkyHalfR - r0, g_SkyHalfG - g0, g_SkyHalfB - b0, 0x555);
            break;
        case 1:
            dr = (g_SkyHalfR - r0) >> 1;
            dg = (g_SkyHalfG - g0) >> 1;
            db = (g_SkyHalfB - b0) >> 1;
            break;
        }
        for (i = 0; i <= g_SkyLowBands; i++) {
            setRGB0(prim, r + dr, g + dg, b + db);
            setRGB1(prim, r + dr, g + dg, b + db);
            setRGB2(prim, r, g, b);
            setRGB3(prim, r, g, b);
            r += dr;
            g += dg;
            b += db;
            prim++;
        }
    }
    /* Bandas de arriba: del horizonte al color del cielo. */
    switch (g_SkyLowBands) {
    case 0:
        dr = (g_SkyColR - g_SkyHalfR) >> 3;
        dg = (g_SkyColG - g_SkyHalfG) >> 3;
        db = (g_SkyColB - g_SkyHalfB) >> 3;
        break;
    case 1:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x249);
        break;
    case 2:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x2AB);
        break;
    case 3:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x333);
        break;
    case 4:
        dr = (g_SkyColR - g_SkyHalfR) >> 2;
        dg = (g_SkyColG - g_SkyHalfG) >> 2;
        db = (g_SkyColB - g_SkyHalfB) >> 2;
        break;
    case 5:
        SKY_STEP(g_SkyColR - g_SkyHalfR, g_SkyColG - g_SkyHalfG, g_SkyColB - g_SkyHalfB, 0x555);
        break;
    case 6:
        dr = (g_SkyColR - g_SkyHalfR) >> 1;
        dg = (g_SkyColG - g_SkyHalfG) >> 1;
        db = (g_SkyColB - g_SkyHalfB) >> 1;
        break;
    case 7:
        break;
    }
    r = g_SkyHalfR;
    g = g_SkyHalfG;
    b = g_SkyHalfB;
    n = 7 - g_SkyLowBands;
    for (i = 0; i < n; i++) {
        setRGB0(prim, r + dr, g + dg, b + db);
        setRGB1(prim, r + dr, g + dg, b + db);
        setRGB2(prim, r, g, b);
        setRGB3(prim, r, g, b);
        r += dr;
        g += dg;
        b += db;
        prim++;
    }
}
#endif

void Sky_FillGradientAlt(s32 idx);
void Sky_FillGradient(s32 idx);

#ifndef LEVEL2P
/* Recalcula el degradado del cielo (una vez por búfer) y enlaza sus 8 bandas al fondo de la tabla de ordenación. */
void Sky_DrawGradient(DrawCtx *ctx) {
    s32 bufIdx = ctx->bufIdx;

    if (g_SkyFrame != bufIdx) {
        POLY_G4 *prim;
        u32 *ot;
        s32 i;

        prim = &g_SkyBands[bufIdx * 8];
        g_SkyFrame = bufIdx;
        ot = ctx->ot;
        if (g_Paused == 0) {
            if (g_LevelParams.mission == 2 && g_LevelParams.level == 3) {
                Sky_FillGradientAlt(bufIdx);
            } else {
                Sky_FillGradient(bufIdx);
            }
        }
        for (i = 0; i < 8; i++) {
            addPrim(&ot[0x1FF], prim);
            prim++;
        }
    }
}
#endif

/* Pantalla de error fatal: un cuadro cuyas esquinas toman su color de los bits del código y del valor. No vuelve. */
void Fatal_ShowCode(u32 code, u32 value) {
    DRAWENV draw[2];
    DISPENV disp[2];
    POLY_G4 poly;
    u32 ot[1];
    u32 r;
    u32 g;
    u32 b;

    SetGraphDebug(0);
    VSyncCallback(0);
    DrawSyncCallback(0);
    /* Entorno de dibujo propio, sin callbacks de VSync ni de DrawSync: un cuadro a toda pantalla con degradado: el
       color de arriba a la izquierda son los bits 0-2 del código y los otros tres vértices los bits 0-8 del valor. */
    SetDefDrawEnv(&draw[0], 0, 0, 320, 240);
    SetDefDrawEnv(&draw[1], 0, 240, 320, 240);
    SetDefDispEnv(&disp[0], 0, 240, 320, 240);
    SetDefDispEnv(&disp[1], 0, 0, 320, 240);
    draw[0].isbg = draw[1].isbg = 0;
    setRGB0(&draw[0], 0x80, 0x80, 0x80);
    setRGB0(&draw[1], 0x80, 0x80, 0x80);
    setPolyG4(&poly);
    SetSemiTrans(&poly, 0);
    r = code & 1;
    g = code >> 1 & 1;
    b = code >> 2 & 1;
    setRGB0(&poly, r * 255, g * 255, b * 255);
    r = value & 1;
    g = value >> 1 & 1;
    b = value >> 2 & 1;
    setRGB3(&poly, r * 255, g * 255, b * 255);
    r = value >> 3 & 1;
    g = value >> 4 & 1;
    b = value >> 5 & 1;
    setRGB2(&poly, r * 255, g * 255, b * 255);
    r = value >> 6 & 1;
    g = value >> 7 & 1;
    b = value >> 8 & 1;
    setRGB1(&poly, r * 255, g * 255, b * 255);
    setXY4(&poly, 0, 0, 0x200, 0, 0, 0xF0, 0x200, 0xF0);
    ClearOTag(ot, 1);
    AddPrim(ot, &poly);
    /* Se dibuja para siempre, alternando los dos búferes. */
    while (1) {
        DrawSync(0);
        VSync(0);
        PutDispEnv(&disp[0]);
        PutDrawEnv(&draw[0]);
        DrawOTag(ot);
        DrawSync(0);
        VSync(0);
        PutDispEnv(&disp[1]);
        PutDrawEnv(&draw[1]);
        DrawOTag(ot);
    }
}

#ifndef LEVEL2P
ASM_PAD(1);
#endif
