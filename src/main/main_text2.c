#include "slus.h"

#define HEAP_MAGIC 0xB562439F

/* Bloque del heap propio: 16 bytes de cabecera delante de cada reserva. `check` permite
 * detectar cabeceras corruptas («Memory overrun detected during free()»). */
typedef struct HeapBlock {
    u32 size;               /* en unidades de 16 bytes, cabecera incluida */
    struct HeapBlock *next; /* siguiente bloque libre, por dirección, en círculo; en uso, `a` de HeapAlloc */
    s32 used; /* 0, libre; en uso, 0x80000000, el número de serie (de 0x10000 en 0x10000) y `b` de HeapAlloc */
    u32 check; /* HEAP_MAGIC - (size + next + used) */
} HeapBlock;
/* Caché de directorios ya resueltos: tres tablas circulares en paralelo (nombre de 16 bytes,
 * posición y tamaño, y la suma de los nombres de los directorios que la contienen) con sus punteros de escritura. */
typedef struct DirLoc {
    s32 lba;
    s32 size; /* en sectores para un directorio; para un archivo, en bytes (CdSearchFile, que lee CdLoadFile) */
} DirLoc;
/* Tabla de overlays: menús, misión y pantalla dividida. Todos se cargan en 0x80039D90. */
typedef struct Overlay {
    char *name;
    char *file;
    void (*entry)(void);
} Overlay;
/* El principio de `GameOpts` (shell.h), lo único que mira main. */
typedef struct GameState {
    u8 pad0[0x94]; /* 0x0: el resto de GameOpts, que main no mira */
    s32 mission; /* 0x94: misión elegida en la shell; < 11 entra en LEVEL, otro valor (11) en pantalla dividida */
    s32 level; /* 0x98: nivel; en pantalla dividida, el de LEVEL2P al que main traduce el escenario `g_MultStage` */
} GameState;

/* Funciones de la unidad y de otras bibliotecas (un prototipo por función). */
void *memcpy(void *dst, const void *src, u32 n);
int printf(const char *fmt, ...);
s32 VSync(s32 mode);
void ResetGraph(s32);
void SetGraphDebug(s32);
void DrawSyncCallback(s32);
s32 DrawSync(s32);
s32 DsRead(void *pos, s32 sectors, void *buf, s32 mode);
s32 DsReadSync(u8 *result);
void *DsReadCallback(void *func);
void DsInit(void);
void DsReset(void);
void StopRCnt(u32);
char *strcat(char *dst, const char *src);
u32 strlen(const char *s);
int strcmp(const char *a, const char *b);
void ExitCriticalSection(void);
char *strcpy(char *dst, const char *src);
void DsFlush(void);
void DsIntToPos(s32 sector, void *pos);
void EnterCriticalSection(void);
void PadInitDirect(u8 *, u8 *);
void PadStartCom(void);
void PadStopCom(void);
void ResetCallback(void);
void InterruptCallback(s32, s32);
void VSyncCallback(s32);
void StopCallback(void);
void DsDataCallback(s32);
void DsSyncCallback(s32);
void DsClose(void);
void DsReadyCallback(s32);
void CdReadCallback(s32);
void FlushCache(void);
u8 *CdLoadFile(char *name, s32 *sizep, u8 *dst);
void CDCallback1(u8 status, u8 *result);
void CDCallback2(u8 status, u8 *result);
void ResetHeap(void);
void InitHeap(void *addr, u32 size);
void *malloc(s32 size);
void *HeapAlloc(s32 size, s32 a, s32 b);
void *HeapCalloc(s32 n, s32 size, s32 a, s32 b);
void free(void *p);
s32 LoadOverlayFile(char *name, void *dst);
void CdReadSectors(s32 nsectors, s32 sector, void *buf);
DirLoc *CdSearchFile(DirLoc *out, char *path);
s32 CdFindInDir(s32 *lba, s32 *sectors, char *name);
s32 StrEqual(u8 *a, u8 *b);
void DirCacheAdd(u8 *name, DirLoc *loc, s32 hash);

/* Datos, por orden de dirección (el tipo de cada uno, una sola vez). Los de .sdata/.sbss van siempre `extern` (-G8).
 * El estado de la lectura asíncrona del CD se declara como arrays sin tamaño: así gcc no lo trata como datos pequeños
 * y, como el original, separa %hi/%lo y guarda el %hi en un registro (no va por $gp). Se usa el [0]. */
extern char s_MainCdPathEmpty[]; /* cadena vacía */
extern char s_CdDevice[]; /* prefijo del dispositivo de CD */
extern char s_CdSeparator[]; /* separador de directorios */
extern char s_FileNameTooLong[]; /* aviso: nombre de archivo demasiado largo */
extern char s_MainCdVersion[]; /* sufijo de versión ISO 9660 */
extern char s_RetryingToLoad[]; /* "Retrying to load file:%s %d time(s)" */
extern char s_ErrorNum[]; /* "error: %d" */
extern char s_FailedLoading[]; /* "Failed Loading %s after %d attempts!" */
extern char s_DsReadFailed317[]; /* "FATAL ERROR: DsRead Failed in CDIO.CPP Line 317!" */
extern char s_DsReadFailed334[]; /* ... Line 334 */
extern char s_DsReadFailed352[]; /* ... Line 352 */
extern char s_DsReadFailed382[]; /* ... Line 382 */
extern char s_DsReadFailed397[]; /* ... Line 397 */
extern char s_DsReadFailed419[]; /* ... Line 419 */
extern char s_DsReadFailed549[];
extern char s_RetryingFile[];
extern char s_DsReadFailed567[];
extern char s_HeapInitCalled[]; /* "Custom heap initialization called (addr=0x%lX, size=%lud." */
extern char s_FreeInvalidBlock[]; /* aviso: bloque inválido o corrupto */
extern char s_FreeOverrun[]; /* aviso: se ha escrito más allá del bloque (la cabecera del siguiente está mal) */
extern char s_FreeAlreadyFree[]; /* aviso: el bloque ya está libre */
extern char s_StringFmt[]; /* "%s" */
extern char s_HeapInitReturning[]; /* "Returning from InitHeap()..." */
extern char s_NoRootDirectory[]; /* "DsSearchFile ERROR: No Root Directory for %s" */
extern char s_FileFmt[]; /* "File %s" */
extern char s_PosSizeFmt[]; /* "Pos %d Size %d" */
extern char s_FileNotFound[]; /* "DsSearchFile ERROR: File '%s' not found on CD." */
extern char s_DirNotFound[]; /* "DsSearchFile ERROR: Directory '%s' not found on CD." */
extern char s_FileNotFound2[]; /* "DsSearchFile ERROR: File %s not found on CD." */
extern u8 g_SectorBuf[]; /* un sector (2048 bytes), para leer directorios del CD */
extern u8 *g_CdReadBuf[]; /* búfer de destino */
extern volatile s32 g_CdReadSectors[]; /* número de sectores */
extern volatile s32 g_CdReadBusy[]; /* lectura en curso */
extern u8 g_CdReadPos[]; /* posición en el CD */
extern void *g_CdReadPrevCb[]; /* callback anterior */
extern Overlay g_Overlays[];
/* Entradas de los tres overlays, que g_Overlays cita por su nombre (config/symbols.slus_009.74.txt). El SLUS se enlaza
 * aparte de ellos: aquí se fija la dirección que tienen en su build (research BV2), como D_80000000 o __main. */
#ifndef PORT /* en el puerto, los overlays se enlazan con el resto y las entradas son símbolos de verdad */
__asm__(".globl shell_entry\n\t.set shell_entry, 0x8005FC28\n\t"
        ".globl level_entry\n\t.set level_entry, 0x80064374\n\t"
        ".globl level2p_entry\n\t.set level2p_entry, 0x8005F280");
#endif
extern GameState g_GameOpts;
extern u8 g_PadBufs[]; /* búferes de los dos mandos */
extern u8 g_DirNames[];
extern DirLoc g_DirLocs[];
extern s32 g_DirVals[];
extern HeapBlock *g_HeapRover;
extern HeapBlock *g_HeapFirst;
extern HeapBlock *g_HeapEnd;
extern s32 g_MultStage;
extern char s_NumFmt[];
extern s32 g_RootDirRead; /* ya se leyó el directorio raíz */
extern u8 *g_DirNameNext; /* siguiente hueco de nombres */
extern u8 *g_DirNameLast; /* último hueco válido de nombres */
extern DirLoc *g_DirLocNext; /* siguiente hueco de posiciones */
extern s32 *g_DirValNext; /* siguiente hueco de valores */
extern u8 g_DirCacheUsed; /* la caché de directorios tiene entradas */
extern s32 g_RootDirLba; /* posición del directorio raíz */
extern s32 g_RootDirSectors; /* tamaño en sectores del directorio raíz */
extern void *g_HeapInitAddr;
extern u32 g_HeapInitSize;
extern s32 g_HeapPeak;
extern u32 g_HeapSize;
extern void *g_HeapAddr;
extern s32 g_HeapSerial;
extern s32 g_HeapUsed;
extern u32 g_HeapMinFree;
extern u32 g_HeapFree;
extern void *g_CrtHeapAddr __attribute__((section(".data"))); /* base y tamaño del heap que deja el crt0; el original los lee con lui/lw */
extern u32 g_CrtHeapSize __attribute__((section(".data")));
extern u8 g_OverlayArea[]; /* dirección de carga de los overlays */

/* Construye la ruta de CD de un archivo: prefijo opcional, separador si falta, el nombre en
 * mayúsculas y el sufijo de versión. */
char *CdMakePath(char *dst, u8 *name, s32 withDevice) {
    u8 *s = name;
    u8 *start = s;
    u8 *p;

    strcpy(dst, s_MainCdPathEmpty);
    if (withDevice != 0) {
        strcat(dst, s_CdDevice);
    }
    if (*s != '\\') {
        strcat(dst, s_CdSeparator);
    }
    p = dst + strlen(dst);
    while (*s != 0) {
        if (*s >= 0x61) {
            *p = *s - 0x20;
        } else {
            *p = *s;
        }
        s++;
        p++;
        if (s - start >= 0x7E) {
            printf(s_FileNameTooLong, name, 0x80);
        }
    }
    *p = 0;
    strcat(dst, s_MainCdVersion);
    return dst;
}

/* Lee un sector suelto en g_SectorBuf (para el resto de un archivo que no llena un sector). */
/* Sin `do … while (0)`: con él gcc reparte los registros de otra forma (research AY). */
#define READ_LAST_SECTOR(msg)                                                           \
    {                                                                                   \
        g_CdReadBusy[0] = 1;                                                            \
        g_CdReadPrevCb[0] = DsReadCallback(CDCallback2);                                \
        while (DsRead(g_CdReadPos, 1, g_SectorBuf, 0x80) <= 0) {                        \
            printf(msg);                                                                \
            DsFlush();                                                                  \
            VSync(0);                                                                   \
            VSync(0);                                                                   \
            DsReadCallback(CDCallback2);                                                \
        }                                                                               \
        while (g_CdReadBusy[0] != 0) {                                                  \
        }                                                                               \
    }

/* Lee los sectores enteros del archivo directamente en el búfer de destino. */
#define READ_SECTORS(msg)                                                               \
    {                                                                                   \
        g_CdReadBusy[0] = 1;                                                            \
        g_CdReadPrevCb[0] = DsReadCallback(CDCallback1);                                \
        while (DsRead(g_CdReadPos, g_CdReadSectors[0], g_CdReadBuf[0], 0x80) <= 0) {    \
            printf(msg);                                                                \
            DsFlush();                                                                  \
            VSync(0);                                                                   \
            VSync(0);                                                                   \
            DsReadCallback(CDCallback1);                                                \
        }                                                                               \
        while (g_CdReadBusy[0] != 0) {                                                  \
        }                                                                               \
    }

/* Carga un archivo del CD (CDIO.CPP): busca la ruta (hasta 32 intentos), reserva el búfer si
 * `dst` es NULL (un byte más para el 0 final), lee los sectores enteros y copia el resto desde
 * un sector suelto. Devuelve el búfer (o NULL) y deja el tamaño en `*sizep`. `offset` vale siempre 0: la rama del
 * archivo que no empieza en un sector entero no se usa. */
u8 *CdLoadFile(char *name, s32 *sizep, u8 *dst) {
    DirLoc loc;
    char path[128];
    u32 tries;
    u8 *buf = NULL;
    s32 size = 0;
    u32 offset = 0;
    s32 lba;
    s32 done;
    s32 rest;

    CdMakePath(path, name, 0);
    tries = 1;
    do {
        DirLoc *r = CdSearchFile(&loc, path);

        if ((u32)r + 1 > 1) { /* ni NULL ni -1 */
            goto found;
        }
        printf(s_RetryingToLoad, path, tries);
        printf(s_ErrorNum, r);
        DsFlush();
        DrawSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
    } while (tries++ < 32);
    if (tries >= 32) {
        printf(s_FailedLoading, path, tries);
        goto error;
    }
found:
    DsIntToPos(loc.lba, g_CdReadPos);
    size = loc.size;
    if (dst == NULL) {
        buf = malloc(size + 1);
    } else {
        buf = dst;
    }
    if (buf == NULL) {
        goto error;
    }
    lba = loc.lba;
    g_CdReadBuf[0] = buf;
    if (offset == 0) {
        g_CdReadSectors[0] = size >> 11;
        if (g_CdReadSectors[0] != 0) {
            g_CdReadBusy[0] = 1;
            g_CdReadPrevCb[0] = DsReadCallback(CDCallback1);
            while (DsRead(g_CdReadPos, g_CdReadSectors[0], g_CdReadBuf[0], 0x80) <= 0) {
                DsFlush();
                VSync(0);
                VSync(0);
                DsReadCallback(CDCallback1);
                printf(s_DsReadFailed317);
            }
            while (g_CdReadBusy[0] != 0) {
            }
            done = g_CdReadSectors[0] << 11;
            lba += g_CdReadSectors[0];
                DsIntToPos(lba, g_CdReadPos);
            rest = size - done;
            if (rest != 0) {
                READ_LAST_SECTOR(s_DsReadFailed334);
                g_CdReadBuf[0] = g_CdReadBuf[0] + done;
                memcpy(g_CdReadBuf[0], g_SectorBuf, rest);
            }
        } else {
            READ_LAST_SECTOR(s_DsReadFailed352);
            memcpy(g_CdReadBuf[0], g_SectorBuf, size);
        }
    } else {
        u8 *src = g_SectorBuf;

        src += 0x800 - offset;
        if (offset < size) {
            u32 left;

            memcpy(buf, src, offset);
            left = size - offset;
            g_CdReadSectors[0] = left >> 11;
            g_CdReadBuf[0] = g_CdReadBuf[0] + offset;
            if (g_CdReadSectors[0] != 0) {
                READ_SECTORS(s_DsReadFailed382);
                done = g_CdReadSectors[0] << 11;
                lba += g_CdReadSectors[0];
                DsIntToPos(lba, g_CdReadPos);
                rest = left - done;
                if (rest != 0) {
                    READ_LAST_SECTOR(s_DsReadFailed397);
                    g_CdReadBuf[0] = g_CdReadBuf[0] + done;
                    memcpy(g_CdReadBuf[0], g_SectorBuf, rest);
                }
            } else {
                READ_LAST_SECTOR(s_DsReadFailed419);
                memcpy(g_CdReadBuf[0], g_SectorBuf, left);
            }
        } else {
            memcpy(buf, src, size);
        }
    }
    goto finish;
error:
    if (buf != NULL) {
        free(buf);
    }
    buf = NULL;
finish:
    if (buf != NULL) {
        buf[size] = 0;
    }
    if (sizep != NULL) {
        *sizep = size;
    }
    return buf;
}

/* Callback de lectura de CdLoadFile: si la lectura acabó (2) devuelve el callback anterior y libera la
 * lectura; si no, la vuelve a pedir desde g_CdReadPos al búfer de destino. */
void CDCallback1(u8 status, u8 *result) {
    if (status == 2) {
        DsReadCallback(g_CdReadPrevCb[0]);
        g_CdReadBusy[0] = 0;
        return;
    }
    if (DsRead(g_CdReadPos, g_CdReadSectors[0], g_CdReadBuf[0], 0x80) <= 0) {
        printf(s_DsReadFailed549);
    }
    printf(s_RetryingFile);
}

/* Como CDCallback1, pero relee al búfer de sector g_SectorBuf (READ_LAST_SECTOR: el último sector, incompleto). Fallo
 * del original: relee g_CdReadSectors sectores y no uno; si antes se leyeron varios, el reintento se sale de
 * g_SectorBuf, y con un archivo de menos de un sector (0) no relee nada. */
void CDCallback2(u8 status, u8 *result) {
    if (status == 2) {
        DsReadCallback(g_CdReadPrevCb[0]);
        g_CdReadBusy[0] = 0;
        return;
    }
    if (DsRead(g_CdReadPos, g_CdReadSectors[0], g_SectorBuf, 0x80) <= 0) {
        printf(s_DsReadFailed567);
    }
    printf(s_RetryingFile);
}
ASM_PAD(1);

/* Vuelve a iniciar el heap con la dirección y el tamaño del último InitHeap. */
void ResetHeap(void) {
    InitHeap(g_HeapInitAddr, g_HeapInitSize);
}

/* Inicia el heap: un bloque libre alineado a 16 bytes con todo el tamaño y un centinela al final; cada
 * cabecera lleva su comprobación (HEAP_MAGIC menos sus campos). */
void InitHeap(void *addr, u32 size) {
    HeapBlock *b;
    HeapBlock *end;
    u32 n;

    g_HeapInitAddr = addr;
    g_HeapInitSize = size;
    printf(s_HeapInitCalled, addr, size);
    b = (HeapBlock *)(((u32)addr + 15) & ~15);
    n = (size >> 4) - 2;
    b->check = HEAP_MAGIC - (n + (u32)b);
    g_HeapFree = n;
    g_HeapMinFree = n;
    b->size = n;
    end = b + n;
    g_HeapAddr = addr;
    g_HeapSize = size;
    g_HeapRover = b;
    g_HeapPeak = 0;
    g_HeapUsed = 0;
    b->next = b;
    b->used = 0;
    g_HeapFirst = b;
    end->size = 0;
    end->next = b;
    end->used = 0;
    end->check = HEAP_MAGIC - (u32)b;
    g_HeapEnd = end;
    g_HeapSerial = 0x10000;
    printf(s_HeapInitReturning);
}

/* malloc del juego: HeapAlloc sin dueño ni marca. */
void *malloc(s32 size) {
    return HeapAlloc(size, 0, 0);
}

/* Cortan las interrupciones guardando el registro de estado en la pila, y lo reponen. */
#ifdef PORT /* en el PC no hay interrupciones que cortar */
#define INTS_OFF() ((void) 0)
#define INTS_ON() ((void) 0)
#else
#define INTS_OFF() \
    __asm__ volatile(GTE_INSNS("mfc0 $2, $12\n\tnop\n\taddi $29, $29, -4\n\tsw $2, 0($29)\n\t" \
                               "addiu $3, $0, -1026\n\tand $2, $2, $3\n\tmtc0 $2, $12\n\tnop") : : : "$2", "$3")
#define INTS_ON() \
    __asm__ volatile(GTE_INSNS("lw $2, 0($29)\n\taddi $29, $29, 4\n\tmtc0 $2, $12\n\tnop") : : : "$2")
#endif

/* Reserva `size` bytes (en unidades de 16, más la cabecera) del primer bloque libre que quepa desde g_HeapRover, con las
 * interrupciones cortadas. `a` y `b` van a la cabecera del bloque (`b` con el bit de uso y el número de serie);
 * actualiza libre, usado y pico. */
void *HeapAlloc(s32 size, s32 a, s32 b) {
    HeapBlock *p;
    HeapBlock *prev;
    HeapBlock *start;
    u32 n; /* en unidades de 16 bytes */
    u32 serial;
    u32 left;
    u32 flags;
    u32 magic;

    n = size;
    if (n == 0) {
        return NULL;
    }
    INTS_OFF();
    n = ((n + 15) >> 4) + 1;
    magic = HEAP_MAGIC;
    start = prev = g_HeapRover;
    p = prev->next;
    while (1) {
        left = p->size;
        if (left >= n) {
            break;
        }
        prev = p;
        if (p == start) {
            goto fail;
        }
        p = p->next;
    }
    if (left == n) {
        /* justo: se saca de la lista */
        if (p == prev) {
            goto fail;
        }
        prev->next = p->next;
        prev->check = magic - (prev->size + (u32)prev->next + prev->used);
    } else {
        /* se da el final del bloque */
        left -= n;
        p->size = left;
        p->check = magic - (left + (u32)p->next + p->used);
        p += left;
    }
    flags = b | 0x80000000;
    g_HeapRover = prev;
    serial = g_HeapSerial;
    b = flags | serial;
    p->size = n;
    p->next = (HeapBlock *)a;
    p->used = b;
    p->check = magic - (n + a + b);
    g_HeapFree -= n;
    g_HeapUsed += n;
    if (g_HeapPeak < g_HeapUsed) {
        g_HeapPeak = g_HeapUsed;
    }
    if ((s32)g_HeapFree < (s32)g_HeapMinFree) {
        g_HeapMinFree = g_HeapFree;
    }
    g_HeapSerial = serial + 0x10000;
    INTS_ON();
    return p + 1;

fail:
    INTS_ON();
    return NULL;
}

/* calloc del juego: HeapCalloc sin dueño ni marca. */
void *calloc(s32 n, s32 size) {
    return HeapCalloc(n, size, 0, 0);
}

/* Reserva `n` × `size` bytes con HeapAlloc y los pone a cero de 16 en 16. */
void *HeapCalloc(s32 n, s32 size, s32 a, s32 b) {
    s32 *p;

    if (size != 1) {
        n = n * size;
    }
    if (n == 0) {
        return NULL;
    }
    p = HeapAlloc(n, a, b);
    if (p != NULL) {
        /* La cabecera del bloque (16 bytes antes) guarda su tamaño en unidades de 16 bytes. */
        s32 i = p[-4] - 1;
        s32 *q = p;
        do {
            q[0] = 0;
            q[1] = 0;
            q[2] = 0;
            q[3] = 0;
            q += 4;
        } while (--i);
    }
    return p;
}

/* Devuelve un bloque a la lista de libres, en su sitio por dirección, y lo junta con sus vecinos. Comprueba antes la
 * cabecera del bloque y la del siguiente y que esté en uso; si no, solo avisa por consola. */
void free(void *addr) {
    HeapBlock *b;
    HeapBlock *p;
    HeapBlock *next;
    HeapBlock *end;
    u32 sum;
    char *msg;

    INTS_OFF();
    b = (HeapBlock *)addr - 1;
    sum = b->size + (u32)b->next + b->used + b->check;
    if (sum != HEAP_MAGIC) {
        goto err1;
    }
    end = b + b->size;
    if (end->size + (u32)end->next + end->used + end->check != sum) {
        goto err2;
    }
    if (b->used >= 0) {
        goto err3;
    }
    p = g_HeapRover;
    b->used = 0;
    g_HeapFree += b->size;
    g_HeapUsed -= b->size;
    next = p->next;
    if (p != next) {
        while (1) {
            /* entre p y next, o al final de la lista (que da la vuelta) */
            if ((p < b && b < next) || (p >= next && (p < b || b < next))) {
                break;
            }
            p = next;
            next = p->next;
        }
    }
    if (b + b->size == next) {
        b->size += next->size;
        b->next = next->next;
        if (p == next) {
            p = b;
        }
    } else {
        b->next = next;
    }
    if (p + p->size == b) {
        p->size += b->size;
        p->next = b->next;
        b = p;
    } else {
        p->next = b;
        p->check = HEAP_MAGIC - (p->size + (u32)b + p->used);
    }
    b->check = HEAP_MAGIC - (b->size + (u32)b->next + b->used);
    g_HeapRover = p;
    INTS_ON();
    return;
err1:
    msg = s_FreeInvalidBlock;
    goto fail;
err2:
    msg = s_FreeOverrun;
    goto fail;
err3:
    msg = s_FreeAlreadyFree;
fail:
    INTS_ON();
    printf(s_StringFmt, msg);
}

ASM_PAD(1);

/* Planificador de overlays: en cada vuelta inicia el heap, los mandos y el CD, carga el overlay que toca en
 * g_OverlayArea, cierra el CD, vuelve a iniciar el heap y para los mandos (cada overlay los arranca con sus búferes), lo
 * ejecuta y, al volver, deja el sistema limpio (GPU, contadores, callbacks e interrupciones). Tras SHELL va LEVEL (misión
 * < 11) o LEVEL2P, con el escenario de g_MultStage traducido a su nivel; tras un nivel, otra vez SHELL. El
 * `do … while (0)` (una macro, seguramente) y el `la` sin partir hacen falta para el original (research AY). La primera llamada, a `__main` (constructores, en el crt0), la pone gcc por llamarse main. */
#ifdef PORT
/* Puerto nativo: partidas a dos sin los menús (sala de espera en red, MOH_MATCH, o la de una grabación). 1 si en vez
   de la shell va LEVEL2P, con la partida ya puesta en la memoria (port/crates/moh/src/lobby.rs). */
s32 port_match_next(void);
#endif

void main(void) {
    s32 i;
    s32 ov = 0;

    ResetCallback();
    ResetGraph(0);
    SetGraphDebug(0);
    while (1) {
#ifdef PORT
        if (ov == 0 && port_match_next()) {
            ov = 2;
        }
#endif
        InitHeap(g_CrtHeapAddr, g_CrtHeapSize);
        PadInitDirect(g_PadBufs, g_PadBufs + 0x24);
        PadStartCom();
        VSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
        DsInit();
        CdReadCallback(1);
        VSync(0);
        {
            u8 *base;

            MATCH_LA(base, g_OverlayArea); /* con `g_OverlayArea` en la llamada, cambia el orden (CD1) */
            LoadOverlayFile(g_Overlays[ov].file, base);
        }
        DsFlush();
        DsReset();
        DsClose();
        VSync(0);
        ResetHeap();
        PadStopCom();
        VSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
        g_Overlays[ov].entry();
        ResetGraph(3);
        DrawSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
        VSync(0);
        EnterCriticalSection();
        StopRCnt(0xF2000000);
        StopRCnt(0xF2000001);
        StopRCnt(0xF2000002);
        StopRCnt(0xF2000003);
        ResetGraph(1);
        DsDataCallback(0);
        DsReadCallback(0);
        DsReadyCallback(0);
        DsSyncCallback(0);
        DrawSyncCallback(0);
        VSyncCallback(0);
        for (i = 0; i < 10; i++) {
            MATCH_BLOCK_BEGIN /* bucle de una vuelta: sin él cambia main (CD1) */
                InterruptCallback(i, 0);
            MATCH_BLOCK_END;
            printf(s_NumFmt, i);
        }
        StopCallback();
        ExitCriticalSection();
        ResetGraph(3);
        if (ov != 0) {
            ov = 0;
        } else if (g_GameOpts.mission < 11) {
            ov = 1;
        } else {
            ov = 2;
            g_GameOpts.level = g_MultStage;
            switch (g_MultStage) {
            case 0: g_GameOpts.level = 3; break;
            case 1: g_GameOpts.level = 1; break;
            case 2: g_GameOpts.level = 2; break;
            case 3: g_GameOpts.level = 5; break;
            case 4: g_GameOpts.level = 4; break;
            case 5: g_GameOpts.level = 0; break;
            case 6: g_GameOpts.level = 6; break;
            }
        }
    }
}
RODATA_PAD(1);

/* Carga un overlay del CD en su dirección y limpia la caché de instrucciones (-1 si falla la carga). */
#ifdef PORT
/* Puerto nativo: el código de los tres overlays ya está en el ejecutable. «Cargar» uno es devolver sus datos al estado
   del disco, como hacía la lectura del archivo (port/crates/moh/src/overlay.rs). */
s32 port_overlay_load(char *name);
#endif
s32 LoadOverlayFile(char *name, void *dst) {
#ifdef PORT
    return port_overlay_load(name);
#else
    s32 size;
    s32 ret = 0;

    if (CdLoadFile(name, &size, dst) == 0) {
        ret = -1;
    }
    EnterCriticalSection();
    FlushCache();
    ExitCriticalSection();
    return ret;
#endif
}

/* Aquí acababa un archivo fuente original: la siguiente función empieza alineada en 0x80037370
 * y el original tiene un nop de relleno. Con INCLUDE_ASM venía dentro del .s; en C hay que
 * pedirlo. */
#ifndef PORT
__asm__(".align 3");
#endif

/* Lee `nsectors` sectores desde `sector` a `buf`, reintentando hasta que DsReadSync acaba bien. */
void CdReadSectors(s32 nsectors, s32 sector, void *buf) {
    u8 pos[4];
    u8 result[8];
    s32 r;

    DsIntToPos(sector, pos);
    do {
        while (DsRead(pos, nsectors, buf, 0x80) == 0) {
            DsFlush();
            DrawSync(0);
            VSync(0);
            VSync(0);
            VSync(0);
        }
        do {
            r = DsReadSync(result);
        } while (r > 0);
    } while (r != 0);
}

/* Lee el descriptor de volumen (sector 16) y devuelve la posición y el tamaño en sectores del
 * directorio raíz (registro de directorio en el byte 156 del descriptor). */
void CdGetRootDir(s32 *lba, s32 *sectors) {
    u8 *buf = g_SectorBuf;

    CdReadSectors(1, 16, buf);
    *lba = buf[0x9E];
    *lba += buf[0x9F] << 8;
    *lba += buf[0xA0] << 16;
    *lba += buf[0xA1] << 24;
    *sectors = buf[0xA6];
    *sectors += buf[0xA7] << 8;
    *sectors += buf[0xA8] << 16;
    *sectors += buf[0xA9] << 24;
    *sectors >>= 11;
}

/* Estado de la búsqueda de archivos (sustituta propia de DsSearchFile). */

/* Suma a `hash` los `len` bytes de `q` (de cuatro en cuatro y el resto desplazado); el
 * original repite este código en las tres ramas que bajan a un directorio. */
#define HASH_NAME()                                                           \
    do {                                                                      \
        for (; len >= 4; len -= 4) {                                          \
            hash += *(u32 *)q;                                                \
            q += 4;                                                           \
        }                                                                     \
        for (; len > 0; len--) {                                              \
            hash += *q++ << sh;                                               \
            sh += 8;                                                          \
        }                                                                     \
    } while (0)

/* Resuelve una ruta absoluta (`\\DIR\\ARCHIVO;1`) componente a componente, con la caché de
 * directorios: cada entrada guarda su nombre, su posición y una suma de los nombres de la ruta
 * hasta ella. Deja en `out` la posición y el tamaño en bytes del archivo y devuelve `out`; 0 si
 * no hay raíz o no está el archivo, -1 si falta un directorio. */
DirLoc *CdSearchFile(DirLoc *out, char *path) {
    char name[16];
    s32 lba;
    s32 sectors;
    s32 depth;
    u8 miss = 0;
    char *s;
    u8 *cname = g_DirNames;
    DirLoc *cloc = g_DirLocs;
    s32 *cval = g_DirVals;
    s32 hash = 0;

    if (*path != '\\') {
        printf(s_NoRootDirectory, path);
        return 0;
    }
    if (g_RootDirRead == 0) {
        CdGetRootDir(&lba, &sectors);
        g_RootDirRead = 1;
        g_RootDirLba = lba;
        g_RootDirSectors = sectors;
    } else {
        lba = g_RootDirLba;
        sectors = g_RootDirSectors;
    }
    s = path;
    /* Como mucho 8 niveles. La comprobación va dentro del cuerpo (tras abrir un bloque con
     * declaraciones) para que gcc no la lleve al final del bucle: el original la tiene arriba. */
    for (depth = 0;; depth++) {
        char *p;

        if (depth >= 8) {
            break;
        }
        s++;
        name[0] = 0;
        p = name;
        while (*s != '\\' && *s != 0) {
            *p++ = *s++;
        }
        *p = 0;
        if (*s == 0) {
            if (g_DirCacheUsed != 0 && miss == 0) {
                s32 size;
                s32 hit = 0;
                u8 *n = cname;
                DirLoc *l = cloc;
                s32 *v = cval;

                for (; n < g_DirNameNext; n += 16, l++, v++) {
                    if (*v == hash && StrEqual(name, n)) {
                        hit = 1;
                        break;
                    }
                }
                if (hit) {
                    out->lba = l->lba;
                    out->size = l->size;
                    return out;
                }
                size = CdFindInDir(&lba, &sectors, name);
                if (size != 0) {
                    printf(s_FileFmt, path);
                    printf(s_PosSizeFmt, lba, size);
                    out->size = size;
                    out->lba = lba;
                    DirCacheAdd(name, out, hash);
                    return out;
                }
                printf(s_FileNotFound, path);
                return 0;
            } else {
                s32 size = CdFindInDir(&lba, &sectors, name);

                if (size != 0) {
                    g_DirCacheUsed = 1;
                    printf(s_FileFmt, path);
                    printf(s_PosSizeFmt, lba, size);
                    out->size = size;
                    out->lba = lba;
                    DirCacheAdd(name, out, hash);
                    return out;
                }
                printf(s_FileNotFound, path);
                return 0;
            }
        } else {
            if (g_DirCacheUsed != 0 && miss == 0) {
                s32 hit = 0;
                u8 *n = cname;
                DirLoc *l = cloc;
                s32 *v = cval;

                for (; n < g_DirNameNext; n += 16, l++, v++) {
                    if (*v == hash && StrEqual(name, n)) {
                        hit = 1;
                        break;
                    }
                }
                if (hit) {
                    s32 len = strlen(name);
                    s32 sh = 0;
                    u8 *q = name;

                    cloc = l;
                    lba = l->lba;
                    sectors = l->size;
                    cname = n;
                    cval = v;
                    HASH_NAME();
                    continue;
                }
                if (CdFindInDir(&lba, &sectors, name) != 0) {
                    s32 len = strlen(name);
                    s32 sh = 0;
                    u8 *q = name;

                    miss = 1;
                    l->lba = lba;
                    l->size = sectors;
                    DirCacheAdd(name, l, hash);
                    HASH_NAME();
                    continue;
                }
            } else {
                if (CdFindInDir(&lba, &sectors, name) != 0) {
                    s32 len = strlen(name);
                    s32 sh = 0;
                    u8 *q = name;

                    miss = 1;
                    g_DirCacheUsed = 1;
                    g_DirLocNext->lba = lba;
                    g_DirLocNext->size = sectors;
                    DirCacheAdd(name, g_DirLocNext, hash);
                    HASH_NAME();
                    continue;
                }
            }
            printf(s_DirNotFound, path);
            return (DirLoc *)-1;
        }
    }
    printf(s_FileNotFound2, path);
    return 0;
}

/* Busca `name` en un directorio ISO 9660 (`*lba`, `*sectors`). Si lo encuentra, deja en
 * `*lba`/`*sectors` la posición y el tamaño en sectores de la entrada y devuelve su tamaño en
 * bytes; si no, devuelve 0. */
s32 CdFindInDir(s32 *lba, s32 *sectors, char *name) {
    char ent[16];
    s32 sec;

    for (sec = 0; sec < *sectors; sec++) {
        s32 off;

        CdReadSectors(1, *lba + sec, g_SectorBuf);
        off = 0;
        while (g_SectorBuf[off] != 0) {
            s32 i;
            s32 j;
            s32 end;
            s32 len;
            s32 entSize;
            s32 entLba = g_SectorBuf[off + 2];

            entLba += g_SectorBuf[off + 3] << 8;
            entLba += g_SectorBuf[off + 4] << 16;
            entLba += g_SectorBuf[off + 5] << 24;
            entSize = g_SectorBuf[off + 10];
            entSize += g_SectorBuf[off + 11] << 8;
            entSize += g_SectorBuf[off + 12] << 16;
            entSize += g_SectorBuf[off + 13] << 24;
            len = g_SectorBuf[off + 32] + 32;
            end = off + len;
            j = 0;
            i = off + 33;
            while (i <= end) {
                ent[j++] = g_SectorBuf[i++];
            }
            ent[j] = 0;
            if (strcmp(ent, name) == 0) {
                *lba = entLba;
                *sectors = (u32)entSize >> 11;
                return entSize;
            }
            off += g_SectorBuf[off];
        }
    }
    return 0;
}

#ifndef PORTABLE
/* La palabra de `p` y `p` cuatro bytes más allá. Cast como lvalue: extensión de gcc 2.x que ningún compilador de hoy
   acepta; las formas estándar (la de PORTABLE, o leer y sumar 4 aparte) cambian el código (research CE2). */
#define NEXT_U32(p) (*((u32 *)(p))++)
#else
#define NEXT_U32(p) (*(u32 *)(((p) += 4) - 4))
#endif

/* Devuelve 1 si las dos cadenas son iguales (misma longitud y mismos bytes), 0 si no. */
s32 StrEqual(u8 *a, u8 *b) {
    u8 *ca;
    u8 *cb;
    u32 la = strlen(a);
    u32 n = strlen(b);

    if (la != n) {
        return 0;
    }
    while (n >= 4) {
        if (NEXT_U32(b) != NEXT_U32(a)) {
            return 0;
        }
        n -= 4;
    }
    ca = a;
    cb = b;
    while (n-- != 0) {
        if (*ca++ != *cb++) {
            return 0;
        }
    }
    return 1;
}

/* Añade una entrada a la caché de directorios (nombre, posición y tamaño, y la suma `hash` de los nombres de los
 * directorios que la contienen) y avanza los punteros (circular). */
void DirCacheAdd(u8 *name, DirLoc *loc, s32 hash) {
    u8 *cs;
    u8 *cd;
    u8 *dst = g_DirNameNext;
    u8 *src = name;
    u32 n = strlen(name);

    while (n >= 4) {
        NEXT_U32(dst) = NEXT_U32(src);
        n -= 4;
    }
    cs = src;
    cd = dst;
    while (n-- != 0) {
        *cd++ = *cs++;
    }
    *cd = 0;
    g_DirLocNext->lba = loc->lba;
    g_DirLocNext->size = loc->size;
    *g_DirValNext = hash;
    g_DirNameNext += 16;
    g_DirLocNext += 1;
    g_DirValNext += 1;
    if (g_DirNameLast < g_DirNameNext) {
        g_DirNameNext = g_DirNames;
        g_DirLocNext = g_DirLocs;
        g_DirValNext = g_DirVals;
    }
}

/* Fin del archivo fuente original: relleno hasta 0x80037D90, donde empiezan los datos. */
#ifndef PORT
__asm__(".align 3");
#endif

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_NoRootDirectory);

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_FileFmt);

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_PosSizeFmt);

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_FileNotFound);

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_DirNotFound);

INCLUDE_RODATA("asm/main/nonmatchings/main_text2", s_FileNotFound2);
