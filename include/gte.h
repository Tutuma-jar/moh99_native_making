#ifndef GTE_H
#define GTE_H

/*
 * Instrucciones del GTE (coprocesador 2 de la PS1) desde C.
 *
 * El original usa las macros de ensamblador en línea del SDK (gte_ldv0, gte_rtps...): cada una
 * deja en el código unas instrucciones `mtc2`/`ctc2`/`lwc2`/`swc2`/`mfc2`/`cfc2`/`cop2` fijas.
 * Mientras no se identifique cada macro, las instrucciones seguidas se escriben tal cual en una
 * sola sentencia:
 *
 *   __asm__ volatile(GTE_INSNS("mtc2 %0, $9\n\tmtc2 %1, $10") : : "r"(x), "r"(y));
 *
 * (salidas `"=r"`/`"=m"` antes de los segundos dos puntos, entradas `"r"`/`"m"` después; `%N`
 * numera primero las salidas). Tienen que ir en UNA sentencia: GTE_INSNS las encierra entre
 * `.set noreorder`/`.set reorder`, y entre dos sentencias el ensamblador añadiría `nop`.
 * Las órdenes (`cop2 0x...`) van con los `nop` que las preceden en el original (las macros del
 * SDK ponen dos).
 */
#define GTE_INSNS(body) ".set noreorder\n\t" body "\n\t.set reorder"

/* Bits de FLAG (gte_stflg): lo que se ha salido de rango en la última orden. */
#define GTE_FLAG_ERROR 0x80000000 /* resumen: alguno de los que importan */
#define GTE_FLAG_IR1   0x1000000
#define GTE_FLAG_IR2   0x800000
#define GTE_FLAG_IR3   0x400000
#define GTE_FLAG_SZ    0x40000 /* SZ3 u OTZ */
#define GTE_FLAG_DIV   0x20000 /* la división: el punto está demasiado cerca */
#define GTE_FLAG_SX    0x4000 /* SX2 */
#define GTE_FLAG_SY    0x2000 /* SY2 */
#define GTE_FLAG_ANY   0x7FFD8000 /* cualquiera de los que importan, salvo la división */

/* Tipos de libgte (PSY-Q). */
typedef struct {
    s16 m[3][3];
    s32 t[3];
} MATRIX;

typedef struct {
    s32 vx;
    s32 vy;
    s32 vz;
    s32 pad;
} VECTOR;

typedef struct {
    s16 vx;
    s16 vy;
    s16 vz;
    s16 pad;
} SVECTOR;

typedef struct {
    u8 r;
    u8 g;
    u8 b;
    u8 cd;
} CVECTOR;

#ifdef PORT
/*
 * Puerto nativo (port/): el GTE es software (port/crates/moh-psx/src/gte.rs). Cada macro hace lo mismo que su versión
 * en asm de abajo, instrucción por instrucción: mtc2/mfc2 (registros de datos), ctc2/cfc2 (de control), lwc2/swc2
 * (memoria <-> registro de datos) y cop2 (orden, con el mismo inmediato que en el original).
 */
void port_gte_mtc2(u32 reg, u32 val);
u32 port_gte_mfc2(u32 reg);
void port_gte_stsxy(u32 *dst, u32 reg); /* *dst = SXYn, y apunta la posición exacta del vértice */
void port_gte_sxy_moved(u32 *dst, const u32 *src); /* el SXY de src se copió a dst: su posición exacta también */
void port_gte_ctc2(u32 reg, u32 val);
u32 port_gte_cfc2(u32 reg);
void port_gte_cmd(u32 op);

#define GTE_W32(p, off) (*(u32 *) ((u8 *) (p) + (off)))
#define GTE_U16(p, off) ((u32) * (u16 *) ((u8 *) (p) + (off)))
#define GTE_S16(p, off) ((u32) (s32) * (s16 *) ((u8 *) (p) + (off)))
#define GTE_MTC2(v, n) port_gte_mtc2((n), (u32) (v))
#define GTE_CTC2(v, n) port_gte_ctc2((n), (u32) (v))
#define GTE_SXY(p, off, n) port_gte_stsxy((u32 *) ((u8 *) (p) + (off)), (n))

#define gte_SetRotMatrix(r0) do { GTE_CTC2(GTE_W32(r0, 0), 0); GTE_CTC2(GTE_W32(r0, 4), 1); \
    GTE_CTC2(GTE_W32(r0, 8), 2); GTE_CTC2(GTE_W32(r0, 12), 3); GTE_CTC2(GTE_W32(r0, 16), 4); } while (0)
#define gte_SetTransMatrix(r0) do { GTE_CTC2(GTE_W32(r0, 20), 5); GTE_CTC2(GTE_W32(r0, 24), 6); \
    GTE_CTC2(GTE_W32(r0, 28), 7); } while (0)
#define gte_SetTransVector(r0) do { GTE_CTC2(GTE_W32(r0, 0), 5); GTE_CTC2(GTE_W32(r0, 4), 6); \
    GTE_CTC2(GTE_W32(r0, 8), 7); } while (0)
#define gte_ldv0(r0) do { GTE_MTC2(GTE_W32(r0, 0), 0); GTE_MTC2(GTE_W32(r0, 4), 1); } while (0)
#define gte_rtv0() port_gte_cmd(0x0486012)
#define gte_rt() port_gte_cmd(0x0480012)
#define gte_stlvnl(r0) do { GTE_W32(r0, 0) = port_gte_mfc2(25); GTE_W32(r0, 4) = port_gte_mfc2(26); \
    GTE_W32(r0, 8) = port_gte_mfc2(27); } while (0)
#define gte_lddp(r0) GTE_MTC2(r0, 8)
#define gte_lddp_n(r0) GTE_MTC2(r0, 8)
#define gte_ldsv(r0) do { GTE_MTC2(GTE_U16(r0, 0), 9); GTE_MTC2(GTE_U16(r0, 2), 10); GTE_MTC2(GTE_U16(r0, 4), 11); } while (0)
#define gte_gpf12() port_gte_cmd(0x0198003D)
#define gte_stsv(r0) do { ((u16 *) (r0))[0] = (u16) port_gte_mfc2(9); ((u16 *) (r0))[1] = (u16) port_gte_mfc2(10); \
    ((u16 *) (r0))[2] = (u16) port_gte_mfc2(11); } while (0)
#define gte_stsv_mac(r0) do { ((u16 *) (r0))[0] = (u16) port_gte_mfc2(25); ((u16 *) (r0))[1] = (u16) port_gte_mfc2(26); \
    ((u16 *) (r0))[2] = (u16) port_gte_mfc2(27); } while (0)
#define gte_stflg(r0) (*(u32 *) (r0) = port_gte_cfc2(31))
#define gte_getflg(r0) ((r0) = port_gte_cfc2(31))
#define gte_getflg_n(r0) ((r0) = port_gte_cfc2(31))
#define gte_ldsxy3(r0, r1, r2) do { GTE_MTC2(GTE_W32(r0, 0), 12); GTE_MTC2(GTE_W32(r1, 0), 13); \
    GTE_MTC2(GTE_W32(r2, 0), 14); } while (0)
#define gte_nclip() port_gte_cmd(0x1400006)
#define gte_ldsz3(r0, r1, r2) do { GTE_MTC2(r0, 17); GTE_MTC2(r1, 18); GTE_MTC2(r2, 19); } while (0)
#define gte_ldsxy3_r(r0, r1, r2) do { GTE_MTC2(r0, 12); GTE_MTC2(r2, 14); GTE_MTC2(r1, 13); } while (0)
#define gte_avsz3() port_gte_cmd(0x158002D)
#define gte_dpct() port_gte_cmd(0x0F8002A)
#define gte_getotz(r0) ((r0) = port_gte_mfc2(7))
#define gte_getmac0(r0) ((r0) = port_gte_mfc2(24))
#define gte_stsxy3_gt3(r0) do { GTE_SXY(r0, 8, 12); GTE_SXY(r0, 0x14, 13); \
    GTE_SXY(r0, 0x20, 14); } while (0)
#define gte_ldrgb3c(r0, r1, r2) do { GTE_MTC2(GTE_W32(r0, 0), 20); GTE_MTC2(GTE_W32(r1, 0), 21); \
    GTE_MTC2(GTE_W32(r2, 0), 22); GTE_MTC2(GTE_W32(r2, 0), 6); } while (0)
#define gte_strgb3_gt3(r0) do { GTE_W32(r0, 4) = port_gte_mfc2(20); GTE_W32(r0, 0x10) = port_gte_mfc2(21); \
    GTE_W32(r0, 0x1C) = port_gte_mfc2(22); } while (0)
#define gte_stopz(r0) (GTE_W32(r0, 0) = port_gte_mfc2(24))
#define gte_stdp(r0) (GTE_W32(r0, 0) = port_gte_mfc2(8))
#define gte_stotz(r0) (GTE_W32(r0, 0) = port_gte_mfc2(7))
#define gte_ncct() port_gte_cmd(0x118043F)
#define gte_strgb3(r0, r1, r2) do { GTE_W32(r0, 0) = port_gte_mfc2(20); GTE_W32(r1, 0) = port_gte_mfc2(21); \
    GTE_W32(r2, 0) = port_gte_mfc2(22); } while (0)
#define gte_ldrgb(r0) GTE_MTC2(GTE_W32(r0, 0), 6)
#define gte_stsxy3_m(r0, r1, r2) do { port_gte_stsxy((u32 *) &(r0), 12); port_gte_stsxy((u32 *) &(r1), 13); \
    port_gte_stsxy((u32 *) &(r2), 14); } while (0)
#define gte_ldopv1SV(r0) do { GTE_CTC2(GTE_S16(r0, 0), 0); GTE_CTC2(GTE_S16(r0, 2), 2); GTE_CTC2(GTE_S16(r0, 4), 4); } while (0)
#define gte_ldopv2SV(r0) do { GTE_MTC2(GTE_S16(r0, 0), 9); GTE_MTC2(GTE_S16(r0, 2), 10); GTE_MTC2(GTE_S16(r0, 4), 11); } while (0)
#define gte_op12() port_gte_cmd(0x178000C)
#define gte_rtps() port_gte_cmd(0x0180001)
#define gte_stsxy(r0) GTE_SXY(r0, 0, 14)
#define gte_rtpt() port_gte_cmd(0x0280030)
#define gte_stsxy3(r0, r1, r2) do { GTE_SXY(r0, 0, 12); GTE_SXY(r1, 0, 13); \
    GTE_SXY(r2, 0, 14); } while (0)
#define gte_ldlvl(r0) do { GTE_MTC2(GTE_W32(r0, 0), 9); GTE_MTC2(GTE_W32(r0, 4), 10); GTE_MTC2(GTE_W32(r0, 8), 11); } while (0)
#define gte_sqr0() port_gte_cmd(0x0A00428)
#define gte_ldsvrtrow0(r0) do { GTE_CTC2(GTE_W32(r0, 0), 0); GTE_CTC2(GTE_W32(r0, 4), 1); } while (0)
#define gte_rtir_sf0() port_gte_cmd(0x041E012)
#define gte_ldv3(r0, r1, r2) do { GTE_MTC2(GTE_W32(r0, 0), 0); GTE_MTC2(GTE_W32(r0, 4), 1); \
    GTE_MTC2(GTE_W32(r1, 0), 2); GTE_MTC2(GTE_W32(r1, 4), 3); GTE_MTC2(GTE_W32(r2, 0), 4); \
    GTE_MTC2(GTE_W32(r2, 4), 5); } while (0)
#define gte_SetGeomScreen(r0) GTE_CTC2(r0, 26)
#define gte_stsz(r0) (GTE_W32(r0, 0) = port_gte_mfc2(19))
#define gte_ldir(a, b, c) do { GTE_MTC2(a, 9); GTE_MTC2(b, 10); GTE_MTC2(c, 11); } while (0)
#define gte_stmac(a, b, c) do { (a) = port_gte_mfc2(25); (b) = port_gte_mfc2(26); (c) = port_gte_mfc2(27); } while (0)
#define gte_mfc2(r0, n) ((r0) = port_gte_mfc2(n))
#define gte_mfc2_nop(r0, n) ((r0) = port_gte_mfc2(n))
#define gte_nop() ((void) 0)
#define gte_rtv0_n() port_gte_cmd(0x0486012)
#define gte_cfc2(r0, n) ((r0) = port_gte_cfc2(n))
#define gte_ctc2(r0, n) GTE_CTC2(r0, n)
#define gte_ctc2_n(r0, n) GTE_CTC2(r0, n)
#define gte_ctc2_2(r0, n, m) do { GTE_CTC2(r0, n); GTE_CTC2(r0, m); } while (0)
#define gte_getsz3(a, b, c) do { (a) = port_gte_mfc2(17); (b) = port_gte_mfc2(18); (c) = port_gte_mfc2(19); } while (0)
#define gte_stsxy3_at(r0, o0, o1, o2) do { GTE_SXY(r0, o0, 12); GTE_SXY(r0, o1, 13); \
    GTE_SXY(r0, o2, 14); } while (0)
#define gte_sqr_r(a, b, c) do { GTE_MTC2(a, 9); GTE_MTC2(b, 10); GTE_MTC2(c, 11); port_gte_cmd(0x0A00428); } while (0)
#define gte_sqr_r2(a, b) do { GTE_MTC2(a, 9); GTE_MTC2(a, 10); GTE_MTC2(b, 11); port_gte_cmd(0x0A00428); } while (0)
#define gte_ldv0_r(xy, z) do { GTE_MTC2(xy, 0); GTE_MTC2(z, 1); } while (0)
#define gte_ldv0_xy(xy) do { GTE_MTC2(xy, 0); GTE_MTC2(0, 1); } while (0)
#define gte_dotrow0(row, v) do { GTE_CTC2(GTE_W32(row, 0), 0); GTE_CTC2(GTE_W32(row, 4), 1); \
    GTE_MTC2(GTE_U16(v, 0), 9); GTE_MTC2(GTE_U16(v, 2), 10); GTE_MTC2(GTE_U16(v, 4), 11); \
    port_gte_cmd(0x041E012); } while (0)
#define gte_dotsv(v) do { GTE_MTC2(GTE_U16(v, 0), 9); GTE_MTC2(GTE_U16(v, 2), 10); GTE_MTC2(GTE_U16(v, 4), 11); \
    port_gte_cmd(0x041E012); } while (0)
#define gte_dotrows02(a, b, v) do { GTE_CTC2(GTE_W32(a, 0), 0); GTE_CTC2(GTE_W32(a, 4), 1); \
    GTE_CTC2(GTE_W32(b, 0), 3); GTE_CTC2(GTE_W32(b, 4), 4); \
    GTE_MTC2(GTE_U16(v, 0), 9); GTE_MTC2(GTE_U16(v, 2), 10); GTE_MTC2(GTE_U16(v, 4), 11); \
    port_gte_cmd(0x041E012); } while (0)
#define gte_ldsvrtrow2(r0) do { GTE_CTC2(GTE_W32(r0, 0), 3); GTE_CTC2(GTE_W32(r0, 4), 4); } while (0)
#define gte_SetBackColor(r, g, b) do { GTE_CTC2((r) << 4, 13); GTE_CTC2((g) << 4, 14); GTE_CTC2((b) << 4, 15); } while (0)
#define gte_SetFarColor(r, g, b) do { GTE_CTC2((r) << 4, 21); GTE_CTC2((g) << 4, 22); GTE_CTC2((b) << 4, 23); } while (0)

#else /* !PORT */

/*
 * Macros del SDK (inline_c.h de PSY-Q) que ya se han identificado en el código. Cargan registros
 * de control del GTE desde un MATRIX (m[3][3] en s16 con relleno hasta 0x14, t[3] en s32).
 */
#define gte_SetRotMatrix(r0) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tctc2 $12, $0\n\tctc2 $13, $1\n\t" \
                               "lw $12, 8(%0)\n\tlw $13, 12(%0)\n\tlw $14, 16(%0)\n\t" \
                               "ctc2 $12, $2\n\tctc2 $13, $3\n\tctc2 $14, $4") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_SetTransMatrix(r0) \
    __asm__ volatile(GTE_INSNS("lw $12, 20(%0)\n\tlw $13, 24(%0)\n\tctc2 $12, $5\n\t" \
                               "lw $14, 28(%0)\n\tctc2 $13, $6\n\tctc2 $14, $7") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_SetTransVector(r0) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tlw $14, 8(%0)\n\t" \
                               "ctc2 $12, $5\n\tctc2 $13, $6\n\tctc2 $14, $7") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_ldv0(r0) \
    __asm__ volatile(GTE_INSNS("lwc2 $0, 0(%0)\n\tlwc2 $1, 4(%0)") : : "r"(r0))
#define gte_rtv0() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0486012"))
#define gte_rt() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0480012"))
#define gte_stlvnl(r0) \
    __asm__ volatile(GTE_INSNS("swc2 $25, 0(%0)\n\tswc2 $26, 4(%0)\n\tswc2 $27, 8(%0)") : : "r"(r0) : "memory")
#define gte_lddp(r0) __asm__ volatile(GTE_INSNS("mtc2 %0, $8") : : "r"(r0))
#define gte_ldsv(r0) \
    __asm__ volatile(GTE_INSNS("lhu $12, 0(%0)\n\tlhu $13, 2(%0)\n\tlhu $14, 4(%0)\n\t" \
                               "mtc2 $12, $9\n\tmtc2 $13, $10\n\tmtc2 $14, $11") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_gpf12() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0198003D"))
#define gte_stsv(r0) \
    __asm__ volatile(GTE_INSNS("mfc2 $12, $9\n\tmfc2 $13, $10\n\tmfc2 $14, $11\n\t" \
                               "sh $12, 0(%0)\n\tsh $13, 2(%0)\n\tsh $14, 4(%0)") \
                     : : "r"(r0) : "$12", "$13", "$14", "memory")
/* Como gte_stsv, pero guarda MAC1-3 ($25-$27) en s16 (macro del SDK sin identificar). */
#define gte_stsv_mac(r0) \
    __asm__ volatile(GTE_INSNS("mfc2 $12, $25\n\tmfc2 $13, $26\n\tmfc2 $14, $27\n\t" \
                               "sh $12, 0(%0)\n\tsh $13, 2(%0)\n\tsh $14, 4(%0)") \
                     : : "r"(r0) : "$12", "$13", "$14", "memory")
#define gte_stflg(r0) \
    __asm__ volatile(GTE_INSNS("cfc2 $12, $31\n\tnop\n\tsw $12, 0(%0)") : : "r"(r0) : "$12", "memory")
/* Como gte_stflg, pero deja la bandera en una variable. */
#define gte_getflg(r0) __asm__ volatile(GTE_INSNS("cfc2 %0, $31\n\tnop") : "=r"(r0))
#define gte_ldsxy3(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("lwc2 $12, 0(%0)\n\tlwc2 $13, 0(%1)\n\tlwc2 $14, 0(%2)") : : "r"(r0), "r"(r1), "r"(r2))
#define gte_nclip() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x1400006"))
#define gte_ldsz3(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("mtc2 %0, $17\n\tmtc2 %1, $18\n\tmtc2 %2, $19") : : "r"(r0), "r"(r1), "r"(r2))
/* Como gte_ldsxy3, con los valores en registros. */
#define gte_ldsxy3_r(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("mtc2 %0, $12\n\tmtc2 %2, $14\n\tmtc2 %1, $13") : : "r"(r0), "r"(r1), "r"(r2))
#define gte_avsz3() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x158002D"))
#define gte_dpct() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0F8002A"))
/* Deja en una variable OTZ o MAC0 (el ensamblador pone el nop si hace falta). */
#define gte_getotz(r0) __asm__ volatile("mfc2 %0, $7" : "=r"(r0))
#define gte_getmac0(r0) __asm__ volatile("mfc2 %0, $24" : "=r"(r0))
#define gte_stsxy3_gt3(r0) \
    __asm__ volatile(GTE_INSNS("swc2 $12, 8(%0)\n\tswc2 $13, 0x14(%0)\n\tswc2 $14, 0x20(%0)") : : "r"(r0) : "memory")
/* Los tres colores y, de código, el del tercero. */
#define gte_ldrgb3c(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("lwc2 $20, 0(%0)\n\tlwc2 $21, 0(%1)\n\tlwc2 $22, 0(%2)\n\tlwc2 $6, 0(%2)") \
                     : : "r"(r0), "r"(r1), "r"(r2))
#define gte_strgb3_gt3(r0) \
    __asm__ volatile(GTE_INSNS("swc2 $20, 4(%0)\n\tswc2 $21, 0x10(%0)\n\tswc2 $22, 0x1C(%0)") : : "r"(r0) : "memory")
#define gte_stopz(r0) __asm__ volatile(GTE_INSNS("swc2 $24, 0(%0)") : : "r"(r0) : "memory")
#define gte_stdp(r0) __asm__ volatile(GTE_INSNS("swc2 $8, 0(%0)") : : "r"(r0) : "memory")
#define gte_stotz(r0) __asm__ volatile(GTE_INSNS("swc2 $7, 0(%0)") : : "r"(r0) : "memory")
#define gte_ncct() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x118043F"))
#define gte_strgb3(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("swc2 $20, 0(%0)\n\tswc2 $21, 0(%1)\n\tswc2 $22, 0(%2)") : : "r"(r0), "r"(r1), "r"(r2) : "memory")
#define gte_ldrgb(r0) __asm__ volatile(GTE_INSNS("lwc2 $6, 0(%0)") : : "r"(r0))
/* Como gte_stsxy3, con los destinos como operandos de memoria. */
#define gte_stsxy3_m(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("swc2 $12, %0\n\tswc2 $13, %1\n\tswc2 $14, %2") : "=m"(r0), "=m"(r1), "=m"(r2))
#define gte_ldopv1SV(r0) \
    __asm__ volatile(GTE_INSNS("lh $12, 0(%0)\n\tlh $13, 2(%0)\n\tctc2 $12, $0\n\tlh $14, 4(%0)\n\t" \
                               "ctc2 $13, $2\n\tctc2 $14, $4") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_ldopv2SV(r0) \
    __asm__ volatile(GTE_INSNS("lh $12, 0(%0)\n\tlh $13, 2(%0)\n\tlh $14, 4(%0)\n\t" \
                               "mtc2 $12, $9\n\tmtc2 $13, $10\n\tmtc2 $14, $11") \
                     : : "r"(r0) : "$12", "$13", "$14")
#define gte_op12() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x178000C"))
#define gte_rtps() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0180001"))
#define gte_stsxy(r0) __asm__ volatile(GTE_INSNS("swc2 $14, 0(%0)") : : "r"(r0) : "memory")
#define gte_rtpt() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0280030"))
#define gte_stsxy3(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("swc2 $12, 0(%0)\n\tswc2 $13, 0(%1)\n\tswc2 $14, 0(%2)") : : "r"(r0), "r"(r1), "r"(r2) : "memory")

#define gte_ldlvl(r0) \
    __asm__ volatile(GTE_INSNS("lwc2 $9, 0(%0)\n\tlwc2 $10, 4(%0)\n\tlwc2 $11, 8(%0)") : : "r"(r0))
#define gte_sqr0() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x0A00428"))
#define gte_ldsvrtrow0(r0) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tctc2 $12, $0\n\tctc2 $13, $1") \
                     : : "r"(r0) : "$12", "$13")
#define gte_rtir_sf0() __asm__ volatile(GTE_INSNS("nop\n\tnop\n\tcop2 0x041E012"))

#define gte_ldv3(r0, r1, r2) \
    __asm__ volatile(GTE_INSNS("lwc2 $0, 0(%0)\n\tlwc2 $1, 4(%0)\n\tlwc2 $2, 0(%1)\n\tlwc2 $3, 4(%1)\n\t" \
                               "lwc2 $4, 0(%2)\n\tlwc2 $5, 4(%2)") : : "r"(r0), "r"(r1), "r"(r2))
#define gte_SetGeomScreen(r0) __asm__ volatile(GTE_INSNS("ctc2 %0, $26") : : "r"(r0))
#define gte_stsz(r0) __asm__ volatile(GTE_INSNS("swc2 $19, 0(%0)") : : "r"(r0) : "memory")

/* Un vector en IR1–IR3 y el resultado de MAC1–MAC3 (como gte_ldsv/gte_stlvnl, pero con tres valores sueltos). */
#define gte_ldir(a, b, c) \
    __asm__ volatile(GTE_INSNS("mtc2 %0, $9\n\tmtc2 %1, $10\n\tmtc2 %2, $11") : : "r"(a), "r"(b), "r"(c))
#define gte_stmac(a, b, c) \
    __asm__ volatile(GTE_INSNS("mfc2 %0, $25\n\tmfc2 %1, $26\n\tmfc2 %2, $27") : "=r"(a), "=r"(b), "=r"(c))
/* Un registro de datos del GTE a una variable. */
#define gte_mfc2(r0, n) __asm__ volatile(GTE_INSNS("mfc2 %0, $" #n) : "=r"(r0))
#define gte_nop() __asm__ volatile("nop")
/* gte_rtv0 con cada instrucción en su sentencia (gcc las cuenta al repartir registros). */
#define gte_rtv0_n()                          \
    __asm__ volatile("nop");                  \
    __asm__ volatile("nop");                  \
    __asm__ volatile("cop2 0x0486012")

/* Un registro de control del GTE a una variable, y al revés. */
#define gte_cfc2(r0, n) __asm__ volatile("cfc2 %0, $" #n : "=r"(r0))
#define gte_ctc2(r0, n) __asm__ volatile("ctc2 %0, $" #n : : "r"(r0))

/* Como gte_mfc2, con un nop detrás. */
#define gte_mfc2_nop(r0, n) __asm__ volatile(GTE_INSNS("mfc2 %0, $" #n "\n\tnop") : "=r"(r0))
/* Como gte_getflg, sin nop. */
#define gte_getflg_n(r0) __asm__ volatile(GTE_INSNS("cfc2 %0, $31") : "=r"(r0))
/* Las tres profundidades a variables. */
#define gte_getsz3(a, b, c) __asm__ volatile("mfc2 %0, $17\n\tmfc2 %1, $18\n\tmfc2 %2, $19" : "=r"(a), "=r"(b), "=r"(c))
/* Las tres posiciones de pantalla a tres offsets de un puntero. */
#define gte_stsxy3_at(r0, o0, o1, o2) \
    __asm__ volatile(GTE_INSNS("swc2 $12, " #o0 "(%0)\n\tswc2 $13, " #o1 "(%0)\n\tswc2 $14, " #o2 "(%0)") : : "r"(r0) : "memory")
/* Cuadrados de tres valores, o de (a, a, b): MAC1–MAC3. */
#define gte_sqr_r(a, b, c) \
    __asm__ volatile(GTE_INSNS("mtc2 %0, $9\n\tmtc2 %1, $10\n\tmtc2 %2, $11\n\tnop\n\tnop\n\tcop2 0x0A00428") \
                     : : "r"(a), "r"(b), "r"(c))
#define gte_sqr_r2(a, b) \
    __asm__ volatile(GTE_INSNS("mtc2 %0, $9\n\tmtc2 %0, $10\n\tmtc2 %1, $11\n\tnop\n\tnop\n\tcop2 0x0A00428") \
                     : : "r"(a), "r"(b))
/* V0 desde dos registros (xy y z). */
#define gte_ldv0_r(xy, z) __asm__ volatile(GTE_INSNS("mtc2 %0, $0\n\tmtc2 %1, $1") : : "r"(xy), "r"(z))
#define gte_ldv0_xy(xy) __asm__ volatile(GTE_INSNS("mtc2 %0, $0\n\tmtc2 $0, $1") : : "r"(xy))
/* Producto de la primera fila de una matriz, o de otro vector, por un vector: MAC1. */
#define gte_dotrow0(row, v) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tctc2 $12, $0\n\tctc2 $13, $1\n\t" \
                               "lhu $12, 0(%1)\n\tlhu $13, 2(%1)\n\tlhu $14, 4(%1)\n\t" \
                               "mtc2 $12, $9\n\tmtc2 $13, $10\n\tmtc2 $14, $11\n\tnop\n\tnop\n\tcop2 0x041E012") \
                     : : "r"(row), "r"(v) : "$12", "$13", "$14")
/* Lo mismo con la primera fila ya cargada. */
#define gte_dotsv(v) \
    __asm__ volatile(GTE_INSNS("lhu $12, 0(%0)\n\tlhu $13, 2(%0)\n\tlhu $14, 4(%0)\n\t" \
                               "mtc2 $12, $9\n\tmtc2 $13, $10\n\tmtc2 $14, $11\n\tnop\n\tnop\n\tcop2 0x041E012") \
                     : : "r"(v) : "$12", "$13", "$14")
/* Y con dos vectores (filas 0 y 2): MAC1 y MAC3. */
#define gte_dotrows02(a, b, v) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tctc2 $12, $0\n\tctc2 $13, $1\n\t" \
                               "lw $12, 0(%1)\n\tlw $13, 4(%1)\n\tctc2 $12, $3\n\tctc2 $13, $4\n\t" \
                               "lhu $12, 0(%2)\n\tlhu $13, 2(%2)\n\tlhu $14, 4(%2)\n\t" \
                               "mtc2 $12, $9\n\tmtc2 $13, $10\n\tmtc2 $14, $11\n\tnop\n\tnop\n\tcop2 0x041E012") \
                     : : "r"(a), "r"(b), "r"(v) : "$12", "$13", "$14")
/* Tercera fila de la matriz de rotación. */
#define gte_ldsvrtrow2(r0) \
    __asm__ volatile(GTE_INSNS("lw $12, 0(%0)\n\tlw $13, 4(%0)\n\tctc2 $12, $3\n\tctc2 $13, $4") : : "r"(r0) : "$12", "$13")
#define gte_SetBackColor(r, g, b) \
    __asm__ volatile(GTE_INSNS("sll $12, %0, 4\n\tsll $13, %1, 4\n\tsll $14, %2, 4\n\tctc2 $12, $13\n\tctc2 $13, $14\n\tctc2 $14, $15") \
                     : : "r"(r), "r"(g), "r"(b) : "$12", "$13", "$14")
#define gte_SetFarColor(r, g, b) \
    __asm__ volatile(GTE_INSNS("sll $12, %0, 4\n\tsll $13, %1, 4\n\tsll $14, %2, 4\n\tctc2 $12, $21\n\tctc2 $13, $22\n\tctc2 $14, $23") \
                     : : "r"(r), "r"(g), "r"(b) : "$12", "$13", "$14")
/* Un registro de control, o dos con el mismo valor, sin planificar. */
#define gte_ctc2_n(r0, n) __asm__ volatile(GTE_INSNS("ctc2 %0, $" #n) : : "r"(r0))
#define gte_ctc2_2(r0, n, m) __asm__ volatile(GTE_INSNS("ctc2 %0, $" #n "\n\tctc2 %0, $" #m) : : "r"(r0))
/* gte_lddp tras un nop. */
#define gte_lddp_n(r0) __asm__ volatile(GTE_INSNS("nop\n\tmtc2 %0, $8") : : "r"(r0))

#endif /* PORT */

#endif /* GTE_H */
