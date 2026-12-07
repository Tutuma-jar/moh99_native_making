/* Puerto nativo: un juego de armas por jugador en LEVEL2P. Lo incluye src/level/load_scene.c, solo con PORT y en LEVEL2P.
 *
 * El juego original carga un solo juego de armas (DATA\TWOPLAYR\WEAPONS\SETn) para los dos jugadores. Aquí, si el motor
 * da al jugador 2 otro (port_weapons2, port/crates/moh/src/lobby.rs), se cargan los dos:
 *
 * - Texturas: las de los cinco juegos van a la misma zona de VRAM (imágenes en x 896-1023, y 256-511; paletas en las
 *   filas 480-495; iconos del marcador en x 992-1015, y 160-211). Las del segundo se suben 64 a la izquierda y 256 más
 *   arriba (x 832-959, y 0-255, libre en todos los escenarios y con todos los personajes) y los iconos 32 a la izquierda;
 *   cada paleta que no sea igual a la del primer juego en su sitio va a un hueco libre (se apuntan los rectángulos que
 *   sube cada .TAF de la partida). Los polígonos de sus modelos se cambian para leer de ahí.
 * - Sonidos: los bancos 1 y 2 de los juegos ponen cada sonido en el mismo número de muestra (las que no traen son de
 *   relleno, de menos de 13 bloques, y Sound_StartVoice no las toca), y los que comparten dos juegos son iguales byte a
 *   byte: se mezclan muestra a muestra.
 * - Modelos: los ObjDef del segundo juego se añaden detrás de los del primero. Las armas que están en los dos se quedan
 *   con el modelo del primero (ObjDef_Find da el primero), que tiene sus texturas en su sitio.
 * - Ranuras: g_SlotWeapons y g_SlotCount quedan para el jugador 1 y g_PortSlotWeapons2 y g_PortSlotCount2 son las del 2
 *   (SLOTS y NSLOTS de level.h).
 *
 * Si no cabe alguna paleta, el jugador 2 se queda con el juego del 1, como en el original. */

s32 port_weapons2(void);
s32 *Tim_UploadList(s32 *p);
void SceneDef_LoadSoundBanks(s32 *table, s32 first);
s32 Sound_LoadBank(void *vabv, s16 k);
extern u8 g_SoundTonePitch[];
extern char s_WeaponsTafPath[];
extern char s_WeaponsDir[];

typedef unsigned long long PortU64;

u8 g_PortSlotWeapons2[8];
s32 g_PortSlotCount2;
s32 g_PortTwoSets; /* 1: el jugador 2 lleva otro juego de armas (s_PortSet2) */

static s32 s_PortSet2;
static s32 s_PortDefs2; /* índice (ObjDef_Get) del primer ObjDef del segundo juego */
static s32 s_PortPatchPolys; /* LoadExtraObjDefs: cambia tpage y CLUT de los polígonos del archivo que carga */
static PortU64 s_PortVram[512]; /* VRAM ocupada: un bit por cada 16 de ancho de cada fila */
static u16 s_PortClutFrom[64];
static u16 s_PortClutTo[64];
static s32 s_PortNumCluts;

static void PortWset_Mark(s32 x, s32 y, s32 w, s32 h) {
    s32 j;
    s32 c;

    for (j = y; j < y + h && j < 512; j++) {
        for (c = x >> 4; c <= (x + w - 1) >> 4 && c < 64; c++) {
            s_PortVram[j] |= (PortU64) 1 << c;
        }
    }
}

/* Lo que sube Tim_UploadList mientras se carga la partida. */
static void PortWset_Note(RECT *r) {
    PortWset_Mark(r->x, r->y, r->w, r->h);
}

/* Al empezar LoadScene: qué juego lleva el jugador 2 y la VRAM vacía salvo las dos vistas (512×480). */
static void PortWset_Begin(void) {
    s32 s2 = port_weapons2();

    g_PortTwoSets = s2 >= 0 && s2 < 5 && s2 != g_MatchWeaponSet;
    s_PortSet2 = s2;
    g_PortSlotCount2 = 0;
    s_PortNumCluts = 0;
    memset(s_PortVram, 0, sizeof(s_PortVram));
    PortWset_Mark(0, 0, 512, 480);
}

/* Un hueco libre de w×1 (x múltiplo de 16) de abajo arriba; lo marca ocupado. */
static s32 PortWset_Alloc(s32 w, s32 *ox, s32 *oy) {
    s32 n = (w + 15) >> 4;
    PortU64 mask = n >= 64 ? ~(PortU64) 0 : (((PortU64) 1 << n) - 1);
    s32 y;
    s32 c;

    for (y = 511; y >= 0; y--) {
        for (c = 0; c + n <= 64; c++) {
            if ((s_PortVram[y] & (mask << c)) == 0) {
                s_PortVram[y] |= mask << c;
                *ox = c << 4;
                *oy = y;
                return 1;
            }
        }
    }
    return 0;
}

/* La CLUT del segundo juego que va en lugar de la `clut` original (la misma si no se ha movido). */
u16 Port_WsetClut(u16 clut) {
    s32 i;

    for (i = 0; i < s_PortNumCluts; i++) {
        if (s_PortClutFrom[i] == clut) {
            return s_PortClutTo[i];
        }
    }
    return clut;
}

/* ¿La paleta de este TIM está igual en el primer juego (`set1`, sus TIM), en el mismo sitio? */
static s32 PortWset_SameClut(s32 *set1, RECT *cr, u32 *caddr) {
    TimImage t;
    s32 *p = set1;

    while (*p == 0x10) {
        OpenTIM(p);
        ReadTIM(&t);
        p += 2;
        if ((t.mode >> 3) & 1) {
            if (t.crect->x == cr->x && t.crect->y == cr->y && t.crect->w == cr->w && t.crect->h == cr->h &&
                memcmp(t.caddr, caddr, cr->w * cr->h * 2) == 0) {
                return 1;
            }
            p = OFF_PTR(p, *p);
        }
        p = OFF_PTR(p, *p);
    }
    return 0;
}

/* Sitio de cada paleta del segundo juego (`set2`) que no está igual en el primero (`set1`). 0 si alguna no cabe. */
static s32 PortWset_PlaceCluts(s32 *set2, s32 *set1) {
    TimImage t;
    s32 *p = set2;

    /* Las imágenes movidas, antes que nada. */
    PortWset_Mark(832, 0, 128, 256);
    PortWset_Mark(960, 160, 24, 52);
    while (*p == 0x10) {
        OpenTIM(p);
        ReadTIM(&t);
        p += 2;
        if ((t.mode >> 3) & 1) {
            u16 from = getClut(t.crect->x, t.crect->y);

            if (Port_WsetClut(from) == from && !PortWset_SameClut(set1, t.crect, t.caddr)) {
                s32 x;
                s32 y;

                if (t.crect->h != 1 || s_PortNumCluts >= 64 || !PortWset_Alloc(t.crect->w, &x, &y)) {
                    return 0;
                }
                s_PortClutFrom[s_PortNumCluts] = from;
                s_PortClutTo[s_PortNumCluts] = getClut(x, y);
                s_PortNumCluts++;
            }
            p = OFF_PTR(p, *p);
        }
        p = OFF_PTR(p, *p);
    }
    return 1;
}

/* Sube las imágenes del segundo juego a su sitio nuevo y devuelve su tabla de bancos de sonido. */
static s32 *PortWset_Upload(s32 *p) {
    TimImage t;

    while (*p == 0x10) {
        RECT r;

        OpenTIM(p);
        ReadTIM(&t);
        p += 2;
        r = *t.prect;
        if (r.x >= 896 && r.y >= 256) {
            r.x -= 64;
            r.y -= 256;
            LoadImage(&r, t.paddr);
        } else if (r.x >= 992 && r.y < 256) {
            r.x -= 32;
            LoadImage(&r, t.paddr);
        } else {
            printf("PORT: imagen del juego de armas en %d,%d fuera de su zona; no se sube\n", r.x, r.y);
        }
        if ((t.mode >> 3) & 1) {
            u16 from = getClut(t.crect->x, t.crect->y);
            u16 to = Port_WsetClut(from);

            if (to != from) {
                r = *t.crect;
                r.x = (to & 0x3F) << 4;
                r.y = to >> 6;
                LoadImage(&r, t.caddr);
            }
            p = OFF_PTR(p, *p);
        }
        p = OFF_PTR(p, *p);
    }
    DrawSync(0);
    return p;
}

/* Carga en el banco k la mezcla de los bancos a y b: cada muestra de a, o la de b si la de a es de relleno. 0 si no cabe
   en la RAM de sonido. */
static s32 PortWset_MergeBank(VabHdr *a, VabHdr *b, s32 k) {
    s32 offA = a->ps * 512 + 0xA20;
    s32 offB = b->ps * 512 + 0xA20;
    u16 *sa = (u16 *) ((u8 *) a + offA - 0x200);
    u16 *sb = (u16 *) ((u8 *) b + offB - 0x200);
    u8 *pa = (u8 *) a + offA;
    u8 *pb = (u8 *) b + offB;
    u8 from[256];
    s32 total = 0;
    s32 j;
    VabHdr *m;
    u16 *sm;
    u8 *dst;

    for (j = 0; j < 256; j++) {
        from[j] = sa[j] < 13 && sb[j] >= 13;
        total += (from[j] ? sb[j] : sa[j]) * 8;
    }
    if (g_SpuAllocNext + total > 0x7FFFF) {
        return 0;
    }
    m = malloc(offA + total);
    if (m == NULL) {
        return 0;
    }
    memcpy(m, a, offA);
    sm = (u16 *) ((u8 *) m + offA - 0x200);
    dst = (u8 *) m + offA;
    for (j = 0; j < 256; j++) {
        if (from[j]) {
            memcpy(dst, pb, sb[j] * 8);
            sm[j] = sb[j];
            dst += sb[j] * 8;
        } else {
            memcpy(dst, pa, sa[j] * 8);
            dst += sa[j] * 8;
        }
        pa += sa[j] * 8;
        pb += sb[j] * 8;
    }
    m->fsize = offA + total;
    Sound_LoadBank(m, k);
    /* El tono de cada muestra (la n está en el tamaño n + 1), el del VAB del que viene. */
    for (j = 1; j < 256; j++) {
        if (from[j]) {
            ((s16 (*)[8]) g_SoundTonePitch)[j - 1][k] = SoundBank_TonePitch(j - 1, b->ps, b);
        }
    }
    free(m);
    return 1;
}

/* LoadScene: el .TAF del juego de armas (`buf`, ya leído): sus texturas y sus bancos de sonido (1 y siguientes) y, si el
   jugador 2 lleva otro, también los de ese. */
static void PortWset_LoadTaf(s32 *buf, char *path) {
    s32 *t1 = Tim_UploadList(buf);
    s32 *buf2;
    s32 *t2;
    u32 i;

    if (g_PortTwoSets) {
        sprintf(path, s_WeaponsTafPath, s_WeaponsDir, g_WeaponSetFiles[s_PortSet2]);
        buf2 = (s32 *) CdLoadFile(path, 0, 0);
        if (buf2 == NULL || !PortWset_PlaceCluts(buf2, buf)) {
            printf("PORT: el juego de armas %d del jugador 2 no cabe en VRAM; lleva el del jugador 1\n", s_PortSet2 + 1);
            g_PortTwoSets = 0;
            s_PortNumCluts = 0;
            if (buf2 != NULL) {
                free(buf2);
            }
        } else {
            printf("PORT: jugador 2 con el juego de armas %d (%d paletas movidas)\n", s_PortSet2 + 1, s_PortNumCluts);
            t2 = PortWset_Upload(buf2);
            for (i = 0; i < (u32) t1[0]; i++) {
                VabHdr *a = (VabHdr *) ((u8 *) t1 + t1[1 + i]);

                if (i >= (u32) t2[0] || !PortWset_MergeBank(a, (VabHdr *) ((u8 *) t2 + t2[1 + i]), 1 + i)) {
                    Sound_LoadBank(a, 1 + i);
                }
            }
            free(buf2);
            return;
        }
    }
    SceneDef_LoadSoundBanks(t1, 1);
}

/* LoadExtraObjDefs, con s_PortPatchPolys: los polígonos del segundo juego leen de sus texturas movidas. */
static void PortWset_PatchPolys(SceneDef *base) {
    SkinPoly *p = base->skinPolys;
    s32 i;

    for (i = 0; i < base->numSkinPolys; i++, p++) {
        u32 tp = p->uv1 >> 16;

        if ((tp & 0x10) && (tp & 0xF) >= 14) {
            tp = (tp & ~0x1F) | ((tp & 0xF) - 1);
        }
        p->uv1 = (p->uv1 & 0xFFFF) | (tp << 16);
        p->uv0 = (p->uv0 & 0xFFFF) | ((u32) Port_WsetClut(p->uv0 >> 16) << 16);
    }
}

/* Los iconos del marcador del jugador 2, del segundo juego: 0x80 más a la izquierda y con sus paletas. */
void Port_WsetHud(PlayerCtl *ctl) {
    s32 k;

    for (k = 0; k < 2; k++) {
        POLY_FT4 *p = &ctl->hudIcon[k];

        p->clut = Port_WsetClut(p->clut);
        p->u0 -= 0x80;
        p->u1 -= 0x80;
        p->u2 -= 0x80;
        p->u3 -= 0x80;
    }
}
