#ifndef GPU_H
#define GPU_H

/* Tipos y macros de libgpu (PSY-Q) que usa el código ya en C. */

typedef struct {
    u32 addr : 24;
    u32 len : 8;
    u8 r0, g0, b0, code;
} P_TAG;

typedef struct LINE_G2 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 r1, g1, b1, p1;
    s16 x1, y1;
} LINE_G2;

/* Línea de tres segmentos con un color por vértice (pad = 0x55555555, la marca de fin). */
typedef struct LINE_G4 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 r1, g1, b1, p1;
    s16 x1, y1;
    u8 r2, g2, b2, p2;
    s16 x2, y2;
    u8 r3, g3, b3, p3;
    s16 x3, y3;
    u32 pad;
} LINE_G4;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct POLY_FT4 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 u0, v0;
    u16 clut;
    s16 x1, y1;
    u8 u1, v1;
    u16 tpage;
    s16 x2, y2;
    u8 u2, v2;
    u16 pad1;
    s16 x3, y3;
    u8 u3, v3;
    u16 pad2;
} POLY_FT4;

typedef struct TILE_1 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
} TILE_1;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct LINE_F2 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    s16 x1, y1;
} LINE_F2;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct POLY_F4 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    s16 x1, y1;
    s16 x2, y2;
    s16 x3, y3;
} POLY_F4;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct POLY_G3 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 r1, g1, b1, pad1;
    s16 x1, y1;
    u8 r2, g2, b2, pad2;
    s16 x2, y2;
} POLY_G3;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct POLY_G4 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 r1, g1, b1, p1;
    s16 x1, y1;
    u8 r2, g2, b2, p2;
    s16 x2, y2;
    u8 r3, g3, b3, p3;
    s16 x3, y3;
} POLY_G4;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct POLY_GT3 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 u0, v0;
    u16 clut;
    u8 r1, g1, b1, p1;
    s16 x1, y1;
    u8 u1, v1;
    u16 tpage;
    u8 r2, g2, b2, p2;
    s16 x2, y2;
    u8 u2, v2;
    u16 pad2;
} POLY_GT3;

typedef struct POLY_GT4 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 u0, v0;
    u16 clut;
    u8 r1, g1, b1, p1;
    s16 x1, y1;
    u8 u1, v1;
    u16 tpage;
    u8 r2, g2, b2, p2;
    s16 x2, y2;
    u8 u2, v2;
    u16 pad2;
    u8 r3, g3, b3, p3;
    s16 x3, y3;
    u8 u3, v3;
    u16 pad3;
} POLY_GT4;

/* Tipada leyendo el código que la escribe por offset (research AD2) */
typedef struct SPRT {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 u0, v0;
    u16 clut;
    s16 w, h;
} SPRT;

/* Cambio de página de textura (SetDrawTPage). */
typedef struct DR_TPAGE {
    u32 tag;
    u32 code[1];
} DR_TPAGE;

/* Modo de dibujo (SetDrawMode). */
typedef struct DR_MODE {
    u32 tag;
    u32 code[2];
} DR_MODE;

/* Ventana de textura (SetTexWindow). */
typedef struct DR_TWIN {
    u32 tag;
    u32 code[2];
} DR_TWIN;

/* Macros de libgpu y libgte (PSY-Q), tal cual en el SDK: los accesos por `P_TAG *` son los que dan el código del
 * original. */
#define getlen(p) (((P_TAG *)(p))->len)
#define setlen(p, _len) (((P_TAG *)(p))->len = (u8)(_len))
#define getcode(p) ((u8)(((P_TAG *)(p))->code))
#define setcode(p, _code) (((P_TAG *)(p))->code = (u8)(_code))
#define setSemiTrans(p, abe) ((abe) ? setcode(p, getcode(p) | 0x02) : setcode(p, getcode(p) & ~0x02))
#define setPolyF3(p) setlen(p, 4), setcode(p, 0x20)
#define setPolyFT3(p) setlen(p, 7), setcode(p, 0x24)
#define setPolyG3(p) setlen(p, 6), setcode(p, 0x30)
#define setPolyGT3(p) setlen(p, 9), setcode(p, 0x34)
#define setPolyF4(p) setlen(p, 5), setcode(p, 0x28)
#define setSprt(p) setlen(p, 4), setcode(p, 0x64)
#define setTile(p) setlen(p, 3), setcode(p, 0x60)
#define setTile1(p) setlen(p, 2), setcode(p, 0x68)
#define setPolyG4(p) setlen(p, 8), setcode(p, 0x38)
#define setPolyFT4(p) setlen(p, 9), setcode(p, 0x2C)
#define setPolyGT4(p) setlen(p, 12), setcode(p, 0x3C)
#define setLineF2(p) setlen(p, 3), setcode(p, 0x40)
#define setRECT(r, _x, _y, _w, _h) (r)->x = (_x), (r)->y = (_y), (r)->w = (_w), (r)->h = (_h)
#define setWH(p, _w, _h) (p)->w = (_w), (p)->h = (_h)
#define setRGB0(p, _r0, _g0, _b0) (p)->r0 = _r0, (p)->g0 = _g0, (p)->b0 = _b0
#define setRGB1(p, _r1, _g1, _b1) (p)->r1 = _r1, (p)->g1 = _g1, (p)->b1 = _b1
#define setRGB2(p, _r2, _g2, _b2) (p)->r2 = _r2, (p)->g2 = _g2, (p)->b2 = _b2
#define setRGB3(p, _r3, _g3, _b3) (p)->r3 = _r3, (p)->g3 = _g3, (p)->b3 = _b3
#define setXY0(p, _x0, _y0) (p)->x0 = (_x0), (p)->y0 = (_y0)
#define setXY2(p, _x0, _y0, _x1, _y1) (p)->x0 = _x0, (p)->y0 = _y0, (p)->x1 = _x1, (p)->y1 = _y1
#define setXY3(p, _x0, _y0, _x1, _y1, _x2, _y2) \
    (p)->x0 = (_x0), (p)->y0 = (_y0), (p)->x1 = (_x1), (p)->y1 = (_y1), (p)->x2 = (_x2), (p)->y2 = (_y2)
#define setXY4(p, _x0, _y0, _x1, _y1, _x2, _y2, _x3, _y3) \
    (p)->x0 = (_x0), (p)->y0 = (_y0), (p)->x1 = (_x1), (p)->y1 = (_y1), \
    (p)->x2 = (_x2), (p)->y2 = (_y2), (p)->x3 = (_x3), (p)->y3 = (_y3)
#define setUV0(p, _u0, _v0) (p)->u0 = (_u0), (p)->v0 = (_v0)
#define setUV3(p, _u0, _v0, _u1, _v1, _u2, _v2) \
    (p)->u0 = (_u0), (p)->v0 = (_v0), (p)->u1 = (_u1), (p)->v1 = (_v1), (p)->u2 = (_u2), (p)->v2 = (_v2)
#define setUV4(p, _u0, _v0, _u1, _v1, _u2, _v2, _u3, _v3) \
    (p)->u0 = (_u0), (p)->v0 = (_v0), (p)->u1 = (_u1), (p)->v1 = (_v1), \
    (p)->u2 = (_u2), (p)->v2 = (_v2), (p)->u3 = (_u3), (p)->v3 = (_v3)
#define setDrawTPage(p, dfe, dtd, tpage) \
    setlen(p, 1), ((u32 *) (p))[1] = 0xE1000000 | ((dtd) ? 0x200 : 0) | ((dfe) ? 0x400 : 0) | ((tpage) & 0x9FF)
/* Los tres componentes de un Vec3 (coordenadas 16.16). */
#define setVec3(v, _x, _y, _z) (v)->x = _x, (v)->y = _y, (v)->z = _z
#define copyVec3(v0, v1) (v0)->x = (v1)->x, (v0)->y = (v1)->y, (v0)->z = (v1)->z
#define copyVector(v0, v1) (v0)->vx = (v1)->vx, (v0)->vy = (v1)->vy, (v0)->vz = (v1)->vz
#define setVector(v, _x, _y, _z) (v)->vx = _x, (v)->vy = _y, (v)->vz = _z
/* La máscara de x del SDK es 0x3FF, con 0x3C0 (lo mismo tras el >> 6) sale el código del original. */
#define getTPage(tp, abr, x, y) \
    ((((tp) & 3) << 7) | (((abr) & 3) << 5) | (((y) & 0x100) >> 4) | (((x) & 0x3C0) >> 6) | (((y) & 0x200) << 2))
#define getClut(x, y) (((y) << 6) | (((x) >> 4) & 0x3F))
#ifdef PORT
/* Puerto nativo: la tabla de ordenación sigue guardando punteros de 24 bits. El ejecutable (código, datos y la arena
   que hace de RAM) se enlaza por debajo de 16 MB (port/crates/moh/build.rs: /FIXED /BASE), así que cabe; si una
   primitiva quedara más arriba, port_bad_prim lo dice en vez de truncarla en silencio. */
void port_bad_prim(void *p);
#define addPrim(ot, p) ((u32)(p) >> 24 ? port_bad_prim(p) : (void) 0, \
    ((P_TAG *)(p))->addr = ((P_TAG *)(ot))->addr, ((P_TAG *)(ot))->addr = (u32)(p))
#else
#define addPrim(ot, p) (((P_TAG *)(p))->addr = ((P_TAG *)(ot))->addr, ((P_TAG *)(ot))->addr = (u32)(p))
#endif

/* Vértice n (x, y) y color n (r, g, b y lo que siga) de una primitiva como palabra. */
#define PRIM_XY(p, n)  (*(s32 *) &(p)->x##n)
#define PRIM_RGB(p, n) (*(s32 *) &(p)->r##n)

#endif /* GPU_H */
