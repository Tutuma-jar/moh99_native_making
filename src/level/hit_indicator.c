/* Indicador de impacto y anillo de salud del HUD. */
#include "game.h"

extern POLY_F4 g_HealthRing[2][128];
extern POLY_FT4 g_HitQuad[];
extern POLY_F3 g_HitArrows[2][4];

/* Prepara la imagen del indicador de impacto g_HitQuad de un búfer. */
void HitIndicator_InitQuad(s32 bufIdx, s32 unused) {
    POLY_FT4 *prim = &g_HitQuad[bufIdx];

    setlen(prim, 9);
    prim->code = 0x2E;
    prim->tpage = getTPage(0, 0, 0x3C0, 0);
    prim->clut = getClut(0x3E0, 0xF8);
    setUV4(prim, 0x80, 0x60, 0xBF, 0x60, 0x80, 0x9F, 0xBF, 0x9F);
    setRGB0(prim, 0x80, 0x80, 0x80);
}

/* Prepara los triángulos de los indicadores. */
void HitIndicator_InitArrows(s32 unused) {
    s32 ang = 0;
    POLY_F3 *hitArrow = g_HitArrows[0];
    POLY_F3 *b = g_HitArrows[1];

    /* Cuatro flechas rojas semitransparentes (una cada 90°) alrededor del centro del anillo (60, 44), con radio 20;
       en X se dobla por la proporción de la pantalla. */
    for (; ang < 0x1000; b++) {
        s32 cos;
        s32 sin1;
        s32 t = ang + 0x200;
        s32 c0 = rcos(t);
        s32 sin0 = rsin(t);

        t = ang + 0x600;
        cos = rcos(t);
        sin1 = rsin(t);
        setPolyF3(hitArrow);
        setPolyF3(b);
        setRGB0(hitArrow, 0x40, 0, 0);
        setRGB0(b, 0x40, 0, 0);
        hitArrow->code |= 2;
        b->code |= 2;
        hitArrow->x0 = b->x0 = 0x3C;
        hitArrow->y0 = b->y0 = 0x2C;
        hitArrow->x1 = b->x1 = ((sin0 * 0x14) >> 12) * 2 + 0x3C;
        hitArrow->y1 = b->y1 = 0x2C - ((c0 * 0x14) >> 12);
        hitArrow->x2 = b->x2 = ((sin1 * 0x14) >> 12) * 2 + 0x3C;
        hitArrow->y2 = b->y2 = 0x2C - ((cos * 0x14) >> 12);
        ang += 0x400;
        hitArrow++;
    }
}

/* Prepara las 32 primitivas del anillo de salud del HUD (de dos en dos, en un solo paquete) y los indicadores de impacto. */
void HealthRing_Init(s32 unused) {
    s32 ang;
    s32 flag = 0;
    POLY_F4 *healthBar = g_HealthRing[0];
    POLY_F4 *b = g_HealthRing[1];

    /* 32 segmentos de anillo entre radio 14 y 20. Los pares llevan longitud 11 (su POLY_F4, la etiqueta del impar y el
       impar): los impares no se enlazan en la OT (tag 0, un NOP para la GPU) pero se dibujan dentro del paquete del par. */
    for (ang = 0; ang < 0x1000; flag ^= 1, healthBar++, b++, ang += 0x80) {
        s32 cos = rcos(ang);
        s32 sin0 = rsin(ang);
        s32 c1 = rcos(ang + 0x80);
        s32 sin1 = rsin(ang + 0x80);

        if (flag == 0) {
            setlen(healthBar, 11);
            setlen(b, 11);
        } else {
            healthBar->tag = 0;
            b->tag = 0;
        }
        healthBar->code = 0x28;
        b->code = 0x28;
        healthBar->x0 = b->x0 = ((sin0 * 0x14 + 0x800) >> 12) * 2 + 0x3C;
        healthBar->y0 = b->y0 = 0x2C - ((cos * 0x14 + 0x800) >> 12);
        healthBar->x1 = b->x1 = ((sin0 * 0xE + 0x800) >> 12) * 2 + 0x3C;
        healthBar->y1 = b->y1 = 0x2C - ((cos * 0xE + 0x800) >> 12);
        healthBar->x2 = b->x2 = ((sin1 * 0x14 + 0x800) >> 12) * 2 + 0x3C;
        healthBar->y2 = b->y2 = 0x2C - ((c1 * 0x14 + 0x800) >> 12);
        healthBar->x3 = b->x3 = ((sin1 * 0xE + 0x800) >> 12) * 2 + 0x3C;
        healthBar->y3 = b->y3 = 0x2C - ((c1 * 0xE + 0x800) >> 12);
    }
    HitIndicator_InitArrows(unused);
    for (ang = 0; ang < 2; ang++) { /* aquí `ang` es el búfer, 0 y 1 */
        HitIndicator_InitQuad(ang, unused);
    }
}

/* Gira con el rumbo del jugador la aguja del indicador (g_HitQuad del búfer `buf`). */
void HitIndicator_SetQuad(Obj *obj, s32 buf) {
    MATRIX m;
    SVECTOR sxy0;
    SVECTOR sxy1;
    SVECTOR sxy2;
    s16 *poly;
    s32 dx1;
    s32 dx2;
    s32 dy1;
    s32 dy2;

    /* Tres vértices de la aguja girados en Z con el rumbo (al revés) y proyectados a 400. */
    MTX_W(&m, 0) = 0x1000;
    MTX_W(&m, 2) = 0x1000;
    MTX_W(&m, 4) = 0x1000;
    MTX_W(&m, 1) = 0;
    MTX_W(&m, 3) = 0;
    MTX_W(&m, 5) = 0;
    m.t[0] = 0;
    m.t[1] = 0;
    m.t[2] = 201;
    poly = (s16 *) (buf + g_HitQuad);
    RotMatrixZ(-(((PlayerCtl *) obj->ctl)->yaw >> 16), &m);
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
#ifdef PORT
    gte_SetGeomScreen(400);
    gte_ldv3(&g_HitQuadV0, &g_HitQuadV1, &g_HitQuadV2);
    gte_rtpt();
#else
    __asm__ volatile(GTE_INSNS("li $10, 400\n\tctc2 $10, $26\n\t"
                               "la $11, g_HitQuadV0\n\tla $15, g_HitQuadV1\n\tla $10, g_HitQuadV2\n\t"
                               "lwc2 $0, 0($11)\n\tlwc2 $1, 4($11)\n\tlwc2 $2, 0($15)\n\tlwc2 $3, 4($15)\n\t"
                               "lwc2 $4, 0($10)\n\tlwc2 $5, 4($10)\n\tnop\n\tnop\n\tcop2 0x0280030")
                     : : : "$10", "$11", "$15");
#endif
    gte_stsxy3(&sxy0, &sxy1, &sxy2);
    /* Los cuatro puntos del cuadro, simétricos alrededor del primero, con X al doble (píxeles estrechos) y llevados
       a la esquina de la pantalla. */
    dx1 = (sxy1.vx - sxy0.vx) * 2;
    dx2 = (sxy2.vx - sxy0.vx) * 2;
    dy1 = sxy1.vy - sxy0.vy;
    dy2 = sxy2.vy - sxy0.vy;
    sxy0.vx -= 197;
    sxy0.vy -= 76;
    poly[4] = sxy0.vx + dx1;
    poly[8] = sxy0.vx + dx2;
    poly[12] = sxy0.vx - dx2;
    poly[16] = sxy0.vx - dx1;
    poly[5] = sxy0.vy + dy1;
    poly[9] = sxy0.vy + dy2;
    poly[13] = sxy0.vy - dy2;
    poly[17] = sxy0.vy - dy1;
    gte_SetGeomScreen(g_DrawCtx.projDist);
#ifdef PORT
    /* En panorámico el GTE ya estrechó la aguja y la tarjeta estrecha otra vez el HUD: que lo deshaga (gfx.rs). */
    port_gfx_gte_hud(g_HitQuad, sizeof(POLY_FT4) * 2);
#endif
}

/* Una flecha de impacto encendida: cuenta atrás (40 al empezar), opaca y semitransparente en los últimos 25 pasos; no
 * parpadea. */
#define HIT_ARROW(i) (&g_HitArrows[buf][i])

#define BLINK_ARROW(cnt, i)                           \
    if (cnt != 0) {                                   \
        POLY_F3 *q;                                   \
                                                      \
        cnt -= g_FrameSteps + 1;                      \
        v = cnt;                                      \
        if (v < 0) {                                  \
            v = 0;                                    \
        }                                             \
        cnt = v;                                      \
        q = HIT_ARROW(i);                             \
        addPrim(ot, q);                               \
        if (v < 25) {                                 \
            HIT_ARROW(i)->code |= 2;                \
        } else {                                      \
            HIT_ARROW(i)->code &= ~2;               \
        }                                             \
    }

/* Dibuja el indicador de salud de la esquina: el anillo de 32 segmentos, las cuatro flechas de impacto (opacas y
   semitransparentes al final de su cuenta) y la aguja que gira con el rumbo. */
void HitIndicator_Draw(Obj *obj) {
    s32 v;

    if (g_Paused == 0) {
        s32 i;
        s32 b;
        s8 g = 0x40;
        s8 r = 0;
        s32 buf = g_DrawCtx.bufIdx;
        u32 *ot = g_DrawCtx.ot;
        POLY_F4 *prim = g_HealthRing[buf];
        u32 n = obj->health >> 16;

        n >>= 2;
        b = 0;
        HitIndicator_SetQuad(obj, buf);
        /* Los segmentos que ya no tiene (un segmento por cada 4 de salud) casi negros; los que quedan, de verde a
           rojo en degradado. Solo se enlazan los pares: cada uno lleva el impar siguiente en su paquete. */
        for (i = b; i < (s32)(32 - n); prim++, i++) {
            setRGB0(prim, 1, 1, 1);
            if (i < 16) {
                g += 1;
                r += 5;
            } else {
                g -= 5;
                r -= 1;
            }
            if (!(i & 1)) {
                addPrim(ot, prim);
            }
        }
        for (; i < 32; prim++, i++) {
            setRGB0(prim, r, g, b);
            if (i < 16) {
                g += 1;
                r += 5;
            } else {
                g -= 5;
                r -= 1;
            }
            if (!(i & 1)) {
                addPrim(ot, prim);
            }
        }
        /* Las flechas de los lados por los que le han dado y, encima, la aguja. */
        BLINK_ARROW(g_HitBlinkLeft, 2)
        BLINK_ARROW(g_HitBlinkRight, 0)
        BLINK_ARROW(g_HitBlinkFront, 3)
        BLINK_ARROW(g_HitBlinkBack, 1)
        addPrim(ot, &g_HitQuad[buf]);
    }
}

#undef BLINK_ARROW
#undef HIT_ARROW

/* Al recibir daño enciende el indicador del lado del que viene. */
void HitIndicator_Show(Obj *obj, Obj *other) {
    SVECTOR sv;
    VECTOR out;
    MATRIX m;
    s32 x;
    s32 z;
    s32 ax;
    s32 az;
    PlayerCtl *ctl = obj->ctl;

    /* El movimiento del otro (su posición anterior menos la actual) girado al revés que la vista del jugador: el eje
       dominante dice de qué lado viene. La flecha, 40 pasos encendida. */
    setVector(&sv, -(obj->rot.x >> 16), -(ctl->yaw >> 16), -(obj->rot.z >> 16));
    RotMatrixYXZ(&sv, &m);
    gte_SetRotMatrix(&m);
    sv.vx = (other->prevPos.x - other->pos.x) >> 16;
    sv.vy = (other->prevPos.y - other->pos.y) >> 16;
    sv.vz = (other->prevPos.z - other->pos.z) >> 16;
    gte_ldv0(&sv);
    gte_rtv0();
    gte_stlvnl(&out);
    x = out.vx;
    z = out.vz;
    ax = abs(x);
    az = abs(z);
    if (az < ax) {
        if (x < 0) {
            g_HitBlinkLeft = 40;
        }
        if (x > 0) {
            g_HitBlinkRight = 40;
        }
    } else {
        if (z < 0) {
            g_HitBlinkBack = 40;
        }
        if (z > 0) {
            g_HitBlinkFront = 40;
        }
    }
}

ASM_PAD(1);
