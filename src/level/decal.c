/* Marcas en paredes y suelo (impactos). */
#include "game.h"

#ifdef PORT
Decal g_PortDecals[DECAL_COUNT];
#endif

extern SVECTOR g_LastDecalPos;

/* Mueve el centro de una marca para que quepa en el triángulo, en un plano que mira a Y (suelo o techo). */
void Decal_FitOnY(s32 halfX, s32 halfY, s16 *pt) {
    s32 x0 = inl_Min3(pt[8], pt[12], pt[16]);
    s32 x1 = inl_Max3(pt[8], pt[12], pt[16]);
    s32 y0 = inl_Min3(pt[10], pt[14], pt[18]);
    s32 y1 = inl_Max3(pt[10], pt[14], pt[18]);
    s32 dx = abs(x1 - x0);
    s32 dy = abs(y1 - y0);
    s32 bot = pt[2] + halfY;
    s32 right = pt[0] + halfX;
    s32 left = pt[0] - halfX;
    s32 top = pt[2] - halfY;

    /* La marca, cuadrada, no más grande que la caja del triángulo en el plano X-Z (pt[8..18], sus vértices). */
    if (dx < halfX * 2) {
        halfX = dx >> 1;
    }
    if (dy < halfY * 2) {
        halfY = dy >> 1;
    }
    if (halfY < halfX) {
        halfX = halfY;
    } else {
        halfY = halfX;
    }
    /* El centro (pt[0], pt[2]) se corre lo justo para que la marca no salga de la caja; si no cabe por ningún lado,
       se apoya en el borde menor. */
    if (y1 < bot) {
        if (top < y0) {
            pt[2] = y0 + halfY;
        } else {
            pt[2] -= bot - y1;
        }
    } else if (top < y0) {
        pt[2] -= top - y0;
    }
    if (x1 < right) {
        if (left < x0) {
            pt[0] = x0 + halfX;
        } else {
            pt[0] -= right - x1;
        }
    } else if (left < x0) {
        pt[0] -= left - x0;
    }
}

/* Lo mismo en un plano que mira a X. */
void Decal_FitOnX(s32 halfX, s32 halfY, s16 *pt) {
    s32 y0 = inl_Min3(pt[9], pt[13], pt[17]);
    s32 y1 = inl_Max3(pt[9], pt[13], pt[17]);
    s32 x0 = inl_Min3(pt[10], pt[14], pt[18]);
    s32 x1 = inl_Max3(pt[10], pt[14], pt[18]);
    s32 dy = abs(y1 - y0);
    s32 dx = abs(x1 - x0);
    s32 bot = pt[1] + halfY;
    s32 right = pt[2] + halfX;
    s32 left = pt[2] - halfX;
    s32 top = pt[1] - halfY;

    /* Como Decal_FitOnY, en el plano de la normal X. */
    if (dx < halfX * 2) {
        halfX = dx >> 1;
    }
    if (dy < halfY * 2) {
        halfY = dy >> 1;
    }
    if (halfY < halfX) {
        halfX = halfY;
    } else {
        halfY = halfX;
    }
    if (y1 < bot) {
        if (top < y0) {
            pt[1] = y0 + halfY;
        } else {
            pt[1] -= bot - y1;
        }
    } else if (top < y0) {
        pt[1] -= top - y0;
    }
    if (x1 < right) {
        if (left < x0) {
            pt[2] = x0 + halfX;
        } else {
            pt[2] -= right - x1;
        }
    } else if (left < x0) {
        pt[2] -= left - x0;
    }
}

/* Lo mismo en un plano que mira a Z. */
void Decal_FitOnZ(s32 halfX, s32 halfY, s16 *pt) {
    s32 x0 = inl_Min3(pt[8], pt[12], pt[16]);
    s32 x1 = inl_Max3(pt[8], pt[12], pt[16]);
    s32 y0 = inl_Min3(pt[9], pt[13], pt[17]);
    s32 y1 = inl_Max3(pt[9], pt[13], pt[17]);
    s32 dx = abs(x1 - x0);
    s32 dy = abs(y1 - y0);
    s32 bot = pt[1] + halfY;
    s32 right = pt[0] + halfX;
    s32 left = pt[0] - halfX;
    s32 top = pt[1] - halfY;

    /* Como Decal_FitOnY, en el plano de la normal Z. */
    if (dx < halfX * 2) {
        halfX = dx >> 1;
    }
    if (dy < halfY * 2) {
        halfY = dy >> 1;
    }
    if (halfY < halfX) {
        halfX = halfY;
    } else {
        halfY = halfX;
    }
    if (y1 < bot) {
        if (top < y0) {
            pt[1] = y0 + halfY;
        } else {
            pt[1] -= bot - y1;
        }
    } else if (top < y0) {
        pt[1] -= top - y0;
    }
    if (x1 < right) {
        if (left < x0) {
            pt[0] = x0 + halfX;
        } else {
            pt[0] -= right - x1;
        }
    } else if (left < x0) {
        pt[0] -= left - x0;
    }
}

/* Calcula las cuatro esquinas de la marca sobre el plano de la normal, con tamaño al azar. */
s32 Decal_SetQuad(s16 *hit, Decal *decal) {
    SVECTOR r;
    VECTOR t;
    MATRIX m;
    s32 x;
    s32 y;
    s32 z;
    s32 n;
    s32 h = inl_Rand(4) + 5;
    s32 w = h;
    s32 absZ = abs(hit[6]);
    s32 absY = abs(hit[5]);
    s32 absX = abs(hit[4]);
    s32 maxXZ = absZ;

    if (absX >= absZ) {
        maxXZ = absX;
    }
    /* Tamaño de 5 a 8 y encaje en el triángulo según el eje dominante de la normal (hit[4..6]). */
    if (maxXZ < absY) {
        Decal_FitOnY(h, h, hit);
    } else if (absZ < absX) {
        Decal_FitOnX(h, h, hit);
    } else {
        Decal_FitOnZ(h, h, hit);
    }
    /* Un cuadrado en el plano XY, girado para que su normal sea la del impacto (rumbo y cabeceo de la normal) y
       llevado al punto (hit[0..2]). */
    decal->corner[0].vx = decal->corner[2].vx = -w;
    decal->corner[0].vy = decal->corner[1].vy = -h;
    decal->corner[1].vx = decal->corner[3].vx = w;
    decal->corner[2].vy = decal->corner[3].vy = h;
    decal->corner[0].vz = decal->corner[1].vz = decal->corner[2].vz = decal->corner[3].vz = 0;
    r.vy = ratan2(hit[4], hit[6]) + 0x800;
    r.vz = 0;
    z = hit[6];
    x = hit[4];
    gte_sqr_r2(x, z);
    n = hit[5];
    gte_stmac(x, y, z);
    r.vx = ratan2(n, SquareRoot0(x + z)) + 0x1000;
    setVector(&t, hit[0], hit[1], hit[2]);
    RotMatrixYXZ(&r, &m);
    TransMatrix(&m, &t);
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_ldv0(decal->corner);
    gte_rt();
    gte_stsv(decal->corner);
    gte_ldv0(&decal->corner[1]);
    gte_rt();
    gte_stsv(&decal->corner[1]);
    gte_ldv0(&decal->corner[2]);
    gte_rt();
    gte_stsv(&decal->corner[2]);
    gte_ldv0(&decal->corner[3]);
    gte_rt();
    gte_stsv(&decal->corner[3]);
    return 1;
}

/* Añade una marca de impacto (punto y normal) si no cae sobre la anterior. */
s32 Decal_Add(SVECTOR *pos) {
    Decal *decal;
    s32 n = g_DecalIdx;

    /* A menos de 16 de la anterior, o sin normal, no se pone. Se usa la siguiente de las 100 (en anillo) con la
       textura del agujero de bala. */
    if (pos->vx > g_LastDecalPos.vx - 0x10 && pos->vx < g_LastDecalPos.vx + 0x10
        && pos->vy > g_LastDecalPos.vy - 0x10 && pos->vy < g_LastDecalPos.vy + 0x10
        && pos->vz > g_LastDecalPos.vz - 0x10 && pos->vz < g_LastDecalPos.vz + 0x10) {
        return 0;
    }
    if (pos[1].vx == 0 && pos[1].vy == 0 && pos[1].vz == 0) {
        return 0;
    }
    n++;
    if (n >= DECAL_COUNT) {
        n = 0;
    }
    decal = &DECALS[n];
    Decal_SetQuad((s16 *) pos, decal);
    decal->texX = 0x3E0;
    decal->texY = 0xC0;
    decal->texW = 7;
    decal->texH = 0x1F;
    decal->clutX = 0x3E0;
    decal->clutY = 0xFC;
    decal->flags |= DECAL_USED | DECAL_DIRTY0 | DECAL_DIRTY1;
    g_DecalIdx = n;
    g_LastDecalPos = *pos;
    return 1;
}

ASM_PAD(1);
