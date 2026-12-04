/* Lectura del CD: archivos, flujos y opciones del nivel (cd.cpp en el original). */
#include "game.h"

char *strcat(char *, const char *);
void CdMakePath();
s32 CdSearchFile(void *, char *);
void DsIntToPos();
s32 DsPosToInt();
s32 DsRead();
s32 DsReset();
s32 SpuInitHot();
char *strcpy(char *, const char *);
u32 strlen();
void CdStream_Read(void *loc, s32 sectors, s32 slot);
FileInfo *FileList_Find(char *name);

/* Datos del juego, por orden de dirección (el tipo de cada uno, una sola vez). */
extern u8 CDCallback1[];

extern u8 CDCallback2[];
extern u8 g_SectorBuf[];
extern u8 *g_CdReadBuf;
extern volatile s32 g_CdReadSectors;
extern volatile s32 g_CdReadBusy;
extern u8 g_CdReadPos[];
extern s32 g_CdReadPrevCb;
extern char s_CdPathEmpty[];
extern s32 g_CdResumeStream0;
extern FileEnt *g_FileList;

/* Vacía. Cd_LoadFileRetry la llama con 0 si el archivo no existe y con 1 si se agotan los reintentos. */
void CdLoadFail_Stub(s32 code) {
}

/* Callback de DsRead, al acabar una lectura, si hay una reanudación pendiente, sigue leyendo el flujo 0 (compartimentos). */
void CdStream_OnRead(void) {
    u8 loc[8];
    volatile CdStream *f = &g_CdStreams[0];
    s32 ok = 0;

    if (f->active) {
        ok = g_CdResumeStream0 != 0;
    }
    if (ok) {
        *(volatile s32 *) &g_CdResumeStream0 = 0;
        DsIntToPos(f->loc, loc);
        CdStream_Read(loc, 0x32, 0);
    }
}

/* DsInit y callback de lectura de los flujos. */
void CdStream_Init(void) {
    DsInit();
    DsReadCallback(CdStream_OnRead);
}

/* Devuelve 0. level_entry la llama tras Level_InitSystems. */
s32 LevelEntry_Stub(void) {
    return 0;
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_CdPathEmpty);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_Backslash);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_CdFilenameLongerThanMax);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_CdVersion);

extern char s_Backslash[];
extern char s_CdFilenameLongerThanMax[];
extern char s_CdVersion[];

/* Nombre de archivo de CD: raíz, mayúsculas y versión. */
char *CdBuildFileName(char *dst, char *name) {
    char *s;
    char *start;
    char *q;
    u8 c;

    strcpy(dst, s_CdPathEmpty);
    s = name;
    start = name;
    /* Con la raíz delante si no la trae, en mayúsculas (avisa pasados 126 caracteres, pero sigue) y con el sufijo de
       versión de ISO 9660 (s_CdVersion). */
    if (*name != '\\') {
        strcat(dst, s_Backslash);
    }
    q = dst + strlen(dst);
    while ((c = *name) != 0) {
        if (c >= 'a') {
            *q = c - 0x20;
        } else {
            *q = c;
        }
        name++;
        q++;
        if (name - start >= 0x7E) {
            printf(s_CdFilenameLongerThanMax, s, 0x80);
        }
    }
    *q = 0;
    strcat(dst, s_CdVersion);
    return dst;
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_FilelistMallocFailed);

extern char s_FilelistMallocFailed[];
extern char s_RetryingLoadFile[];
extern char s_ErrorFmt[];

/* Busca el archivo en el CD (con reintentos) y lo añade a g_FileList. */
void *FileList_Add(char *name) {
    char buf[0x80];
    FileEnt *file;
    s32 tries = 0;
    char *base = NULL;
    FileEnt *last = g_FileList;
    char *s = CdBuildFileName(buf, name);
    char *path = s;

    /* Al final de la lista; si el CD no encuentra el archivo se reintenta sin fin, cada tres VSyncs. */
    if (last != NULL) {
        WHILE(last->next != NULL) {
            last = last->next;
        }
    }
    file = malloc(sizeof(FileEnt));
    if (file == NULL) {
        printf(s_FilelistMallocFailed);
    } else {
        file->next = NULL;
        while (1) {
            s32 r = CdSearchFile(&file->info.pos, path);

            tries++;
            if (r != 0 && r != -1) {
                if (g_FileList != NULL) {
                    last->next = file;
                } else {
                    g_FileList = file;
                }
                break;
            }
            printf(s_RetryingLoadFile, buf, tries);
            printf(s_ErrorFmt, r);
            DsFlush();
            DrawSync(0);
            VSync(0);
            VSync(0);
            VSync(0);
        }
        /* Se guarda solo el nombre, sin la ruta. */
        for (; *s != 0; s++) {
            if (*s == '\\') {
                base = s + 1;
            }
        }
        strcpy(file->info.name, base);
    }
    return file;
}

/* Libera la lista de ficheros del CD (g_FileList). */
void FileList_Free(void) {
    FileEnt *prev = NULL;

    if (g_FileList != NULL) {
        FileEnt *file;

        /* Libera desde el final, recorriendo la lista entera cada vez. */
        while ((file = g_FileList)->next != NULL) {
            while (file->next != NULL) {
                prev = file;
                file = file->next;
            }
            free(file);
            if (prev != NULL) {
                prev->next = NULL;
            }
        }
        free(g_FileList);
        g_FileList = NULL;
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_RetryingLoadFile);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_ErrorFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedInFrame);

extern char s_DsReadFailedInFrame[];

/* Lanza la lectura (DsRead, sin esperarla) del siguiente tramo de un flujo, como mucho n sectores, y avanza su posición;
 * sin sectores por leer, lo da por acabado. */
void CdStream_Read(void *loc, s32 sectors, s32 slot) {
    volatile CdStream *streams = g_CdStreams;
    volatile CdStream *stream = streams + slot;

    if (stream->size - stream->done < sectors) {
        sectors = stream->size - stream->done;
    }
    if (sectors == 0) {
        stream->active = 0;
        return;
    }
    if (DsRead(loc, sectors, stream->buf, 0x80) <= 0) {
        printf(s_DsReadFailedInFrame, g_FrameCount);
    }
    stream->buf += sectors << 0xB;
    stream->loc += sectors;
    stream->done += sectors;
    stream->left -= sectors;
}

/* Vuelve a llenar el búfer del flujo desde su principio con los sectores siguientes del fichero y deja pendiente
   reanudar el flujo 0. La lectura (CdStream_Read) va siempre al flujo 1 y es de 0x14 sectores como mucho, se pida lo
   que se pida: solo la usa la música (Music_*), con esos mismos valores. */
void CdStream_Refill(s32 slot, s32 sectors) {
    u8 loc[4];
    volatile CdStream *streams = g_CdStreams;
    volatile CdStream *stream = streams + slot;

    stream->unused1D = 0;
    stream->left = sectors;
    stream->buf = stream->bufStart;
    DsIntToPos(stream->loc, loc);
    CdStream_Read(loc, 0x14, 1);
    g_CdResumeStream0 = 1;
}

/* Abre un fichero como flujo: lo busca en g_FileList, reserva el búfer si no se le da y (flujo 1) lanza la primera lectura. */
void *CdStream_Open(char *name, s32 slot, s32 sectors, u8 *buf) {
    s32 loc[2];
    char tmp[128];
    volatile CdStream *stream;
    s32 found = 0;
    FileEnt *file = g_FileList;
    char *baseName = NULL;
    char *path = CdBuildFileName(tmp, name);

    /* Busca el nombre (sin ruta) entre los archivos ya localizados; si no está, lo localiza. */
    while (file != NULL && !found) {
        while (*path != 0) {
            if (*path == '\\') {
                baseName = path + 1;
            }
            path++;
        }
        if (baseName != NULL && strcmp(file->info.name, baseName) == 0) {
            found = 1;
        } else {
            file = file->next;
        }
    }
    if (!found) {
        file = FileList_Add(name);
        if (file == NULL) {
            return 0;
        }
    }
    {
        volatile CdStream *streams = g_CdStreams;

        stream = streams + slot;
        stream->file = &file->info;
        if (buf != NULL) {
            stream->buf = buf;
        } else {
            stream->buf = malloc(stream->file->size + 0x7FF);
        }
        stream->bufStart = stream->buf;
    }
    /* macro en el original: el bucle de una vuelta separa las dos mitades */
    MATCH_BLOCK_BEGIN
        volatile CdStream *streams = g_CdStreams;

        stream = streams + slot;
        stream->done = 0;
        stream->size = (stream->file->size + 0x7FF) / 2048;
        stream->left = sectors;
        stream->loc = stream->file->pos;
        DsIntToPos(stream->loc, loc);
        stream->active = 1;
        g_CdResumeStream0 = 0;
    MATCH_BLOCK_END;
    if (slot == 1) {
        CdStream_Read(loc, 0x14, 1);
    }
    return stream->bufStart;
}

/* Espera a que termine la lectura en curso (DsReadSync). */
void Cd_WaitRead(void) {
    s32 result;

    while (DsReadSync(&result) > 0);
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine549);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine555);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine577);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine582);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine602);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine609);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine641);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine648);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine665);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine672);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine696);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsResetFailedCdLine703);

extern char s_DsReadFailedCdLine549[];
extern char s_DsResetFailedCdLine555[];
extern char s_DsReadFailedCdLine577[];
extern char s_DsResetFailedCdLine582[];
extern char s_DsReadFailedCdLine602[];
extern char s_DsResetFailedCdLine609[];
extern char s_DsReadFailedCdLine641[];
extern char s_DsResetFailedCdLine648[];
extern char s_DsReadFailedCdLine665[];
extern char s_DsResetFailedCdLine672[];
extern char s_DsReadFailedCdLine696[];
extern char s_DsResetFailedCdLine703[];

#define CD_READ(cb, n, buf, m1, m2)                       \
    g_CdReadBusy = 1;                                       \
    g_CdReadPrevCb = DsReadCallback(cb);                      \
    while (DsRead(g_CdReadPos, n, buf, 0x80) <= 0) {       \
        printf(m1);                                       \
        DsFlush();                                        \
        VSync(0);                                         \
        VSync(0);                                         \
        if (DsReset() == 0) {                             \
            printf(m2);                                   \
        }                                                 \
        DsReadCallback(cb);                               \
    }                                                     \
    while (g_CdReadBusy != 0) {                             \
    }

/* Lee un fichero del CD entero, con reintentos y mensajes. */
void *Cd_LoadFileRetry(char *name, s32 *size_out, void *buf) {
    s32 file[2];
    char path[128];
    s32 *e;
    s32 size;
    u32 skip;
    u8 *dst;

    /* Posición y tamaño: de la lista de archivos ya leída o, si no está, buscándolo en el CD (hasta 32 intentos). */
    CdMakePath(path, name, 0);
    e = (s32 *) FileList_Find(path);
    skip = 0;
    if (e == NULL) {
        s32 *r;
        u32 tries = 1;

        do {
            r = (s32 *) CdSearchFile(file, path);
            if ((u32) ((s32) r + 1) >= 2) {
                break;
            }
            printf(s_RetryingLoadFile, path, tries);
            printf(s_ErrorFmt, r);
            DsFlush();
            DrawSync(0);
            VSync(0);
            VSync(0);
            VSync(0);
        } while (tries++ < 0x20);
        if (r == NULL) {
            CdLoadFail_Stub(0);
        }
        if (r == (s32 *) -1 && tries >= 0x20) {
            CdLoadFail_Stub(1);
        }
    }
    if (e != NULL) {
        DsIntToPos(e[0], g_CdReadPos);
        size = e[1];
    } else {
        DsIntToPos(file[0], g_CdReadPos);
        size = file[1];
    }
    if (buf == NULL) {
        dst = malloc(size + 1);
    } else {
        dst = buf;
    }
    if (dst != NULL) {
        s32 sector;
        s32 n;
        u32 rest2;

        g_CdReadBuf = dst;
        sector = DsPosToInt(g_CdReadPos);
        /* Sectores enteros directos al destino y el último trozo por el búfer de un sector; si cabe en uno, solo por
           el búfer. */
        if (skip == 0) {
            g_CdReadSectors = size >> 11;
            if (g_CdReadSectors != 0) {
                CD_READ(CDCallback1, g_CdReadSectors, g_CdReadBuf, s_DsReadFailedCdLine549, s_DsResetFailedCdLine555);
                n = g_CdReadSectors << 11;
                sector += g_CdReadSectors;
                DsIntToPos(sector, g_CdReadPos);
                rest2 = size - n;
                if (rest2 != 0) {
                    CD_READ(CDCallback2, 1, g_SectorBuf, s_DsReadFailedCdLine577, s_DsResetFailedCdLine582);
                    g_CdReadBuf = g_CdReadBuf + n;
                    memcpy(g_CdReadBuf, g_SectorBuf, rest2);
                }
            } else {
                /* Cabe en un sector: se lee al búfer de sector y se copia. */
                g_CdReadBusy = 1;
                g_CdReadPrevCb = DsReadCallback(CDCallback2);
                while (DsRead(g_CdReadPos, 1, g_SectorBuf, 0x80) <= 0); /* el `;` es del original: el bloque se ejecuta siempre */
                {
                    printf(s_DsReadFailedCdLine602);
                    DsFlush();
                    VSync(0);
                    VSync(0);
                    if (DsReset() == 0) {
                        printf(s_DsResetFailedCdLine609);
                    }
                    DsReadCallback(CDCallback2);
                }
                while (g_CdReadBusy != 0);
                memcpy(g_CdReadBuf, g_SectorBuf, size);
            }
        } else {
            /* Restos de una lectura anterior (skip, siempre 0 aquí): primero lo que quedaba en el búfer de sector y
               luego igual que arriba. */
            u8 *src = g_SectorBuf;

            src += 0x800 - skip;

            if (skip < size) {
                u32 rest;

                memcpy(g_CdReadBuf, src, skip);
                rest = size - skip;
                g_CdReadSectors = rest >> 11;
                g_CdReadBuf = g_CdReadBuf + skip;
                if (g_CdReadSectors != 0) {
                    CD_READ(CDCallback1, g_CdReadSectors, g_CdReadBuf, s_DsReadFailedCdLine641,
                            s_DsResetFailedCdLine648);
                    n = g_CdReadSectors << 11;
                    sector += g_CdReadSectors;
                    DsIntToPos(sector, g_CdReadPos);
                    rest2 = rest - n;
                    if (rest2 != 0) {
                        CD_READ(CDCallback2, 1, g_SectorBuf, s_DsReadFailedCdLine665, s_DsResetFailedCdLine672);
                        g_CdReadBuf = g_CdReadBuf + n;
                        memcpy(g_CdReadBuf, g_SectorBuf, rest2);
                    }
                } else {
                    g_CdReadBusy = 1;
                    g_CdReadPrevCb = DsReadCallback(CDCallback2);
                    if (DsRead(g_CdReadPos, 1, g_SectorBuf, 0x80) <= 0) {
                        printf(s_DsReadFailedCdLine696);
                        DsFlush();
                        VSync(0);
                        VSync(0);
                        if (DsReset() == 0) {
                            printf(s_DsResetFailedCdLine703);
                        }
                        DsReadCallback(CDCallback2);
                    }
                    while (g_CdReadBusy != 0);
                    memcpy(g_CdReadBuf, g_SectorBuf, rest);
                }
            } else {
                memcpy(g_CdReadBuf, src, size);
            }
        }
        /* Un 0 detrás, para leerlo como texto. */
        if (dst != NULL) {
            dst[size] = 0;
        }
    }
    if (size_out != NULL) {
        *size_out = size;
    }
    return dst;
}

#undef CD_READ

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_FoundInFileList);

extern char s_FoundInFileList[];

/* Distinto de 0 si los nombres difieren; compara por palabras si `b` está alineado. Mira solo los strlen(a) primeros
   bytes: un `b` más largo que empieza igual cuenta como igual (con strlen(a) < 4 y `b` alineado, `n - 4` da la vuelta
   y compara palabras hasta la primera diferencia). */
static inline s32 inl_NameDiffers(u8 *a, u8 *b) {
    s32 diff;
    u32 i;
    u32 n;

    n = strlen(a);
    diff = 0;
    /* De cuatro en cuatro bytes si `b` está alineado (menos los cuatro últimos), y el resto byte a byte. */
    if (((s32) b & 3) == 0) {
        for (i = 0; i < n - 4; i += 4) {
            if (*(s32 *) a != *(s32 *) b) {
                diff = 1;
                break;
            }
            a += 4;
            b += 4;
        }
    } else {
        i = 0;
    }
    if (diff == 0) {
        u8 *x = a;
        u8 *y = b;

        for (; i < n; i++, y++) {
            if (*x++ != *y) {
                diff = 1;
                break;
            }
        }
    }
    return diff;
}

/* Busca un archivo en g_FileList por lo que sigue a la última '\\' de `name` (sin ninguna, compara
   contra la dirección 0). */
FileInfo *FileList_Find(char *name) {
    u8 *p = name;
    FileInfo *res = NULL;
    FileEnt *file = g_FileList;
    u8 *base = NULL;

    while (*p != 0) {
        if (*p == '\\') {
            base = p + 1;
        }
        p++;
    }
#ifdef PORT
    if (base == NULL) { /* sin '\': en la consola se comparaba con la dirección 0 */
        base = (u8 *) name;
    }
#endif
    WHILE(file != NULL) {
        if (inl_NameDiffers(file->info.name, base) == 0) {
            res = &file->info;
            printf(s_FoundInFileList, name);
            break;
        }
        file = file->next;
    }
    return res;
}

/* Prueba a reservar los tamaños de una lista del mayor índice al menor y devuelve el primero que cabe y su índice. */
void *Mem_AllocFromSizes(s32 *sizes, s32 *out) {
    s32 n;
    void *mem;

    *out = 0;
    mem = NULL; for (n = sizes[0]; n > 0; n--) {
        mem = malloc(sizes[n]);
        if (mem != NULL) {
            *out = n;
            return mem;
        }
    }
    return mem;
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_FailedLoadingAfterAttempts);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_DsReadFailedCdLine867);

/* Aviso de reintento de CdLoadFileBestFit: en LEVEL2P como macro, en LEVEL como inline (inl_LoadRetry). */
#define LOAD_RETRY(nm, i, n)       \
    printf(s_RetryingLoadFile, nm, i);      \
    printf(s_ErrorFmt, n);          \
    DsFlush();                      \
    DrawSync(0);               \
    VSync(0);                       \
    VSync(0);                       \
    VSync(0)

extern char s_FailedLoadingAfterAttempts[];
extern char s_DsReadFailedCdLine867[];

#ifndef LEVEL2P
/* Deja dicho que se reintenta la carga y vacía la cola del CD. */
static __inline__ void inl_LoadRetry(char *name, u32 i, s32 n) {
    printf(s_RetryingLoadFile, name, i);
    printf(s_ErrorFmt, n);
    DsFlush();
    DrawSync(0);
    VSync(0);
    VSync(0);
    VSync(0);
}
#endif

/* Carga del CD un tramo del principio de un archivo, el más largo que cabe en memoria, con reintentos. El primer
   sector es una tabla (número de entradas y el tamaño en bytes de cada tramo); se reserva el de mayor índice que
   cabe (Mem_AllocFromSizes) y se leen sus sectores desde el segundo. Devuelve el bloque y deja en *part el índice
   del tramo (LoadScene: g_ObjDefCount = índice + 1); NULL si falla. */
void *CdLoadFileBestFit(char *name, s32 *part) {
    char buf[0x800];
    char path[0x80];
    s32 f[2];
    s32 res[2];
    u8 loc[8];
    u32 i;
    s32 n;
    void *r = NULL;

    *part = 0;
    CdMakePath(path, name, 0);
    i = 1;
    /* Localiza el archivo con hasta 32 intentos (el `if (i < 0x20)` de después nunca se cumple: el bucle solo sale
       por agotarlos). */
    while (1) {
        n = CdSearchFile(f, path);
        if ((u32) (n + 1) >= 2) {
            goto found;
        }
#ifndef LEVEL2P
        inl_LoadRetry(path, i, n);
#else
        LOAD_RETRY(path, i, n);
#endif
        if (i++ >= 0x20) {
            break;
        }
    }
    if (i < 0x20) {
        goto found;
    }
    printf(s_FailedLoadingAfterAttempts, path, i);
    goto fatal;
found:
    i = 0;
    /* El primer sector es la tabla de tamaños de los tramos: con ella se reserva la memoria. */
    DsIntToPos(f[0], loc);
    WHILE(i++ < 0x20) {
        n = 1;
        if (DsRead(loc, 1, buf, 0x80) != 0) {
            while ((n = DsReadSync(res)) > 0);
            if (n == 0) {
                break;
            }
        }
#ifndef LEVEL2P
        inl_LoadRetry(path, i, n);
#else
        LOAD_RETRY(path, i, n);
#endif
    }
    if (i >= 0x20) {
        goto fatal;
    }
    r = Mem_AllocFromSizes((s32 *) buf, part);
    if (r == NULL) {
        goto fatal;
    }
    /* El tramo elegido, de una vez: los sectores que da su entrada de la tabla. */
    DsIntToPos(f[0] + 1, loc);
    i = 0;
    WHILE(i++ < 0x20) {
        n = 1;
        if (DsRead(loc, ((u32 *) buf)[*part] >> 11, r, 0x80) != 0) {
            while ((n = DsReadSync(res)) > 0);
            if (n == 0) {
                break;
            }
        }
#ifndef LEVEL2P
        inl_LoadRetry(path, i, n);
#else
        LOAD_RETRY(path, i, n);
#endif
    }
    if (i >= 0x20) {
    fatal:
        printf(s_DsReadFailedCdLine867);
        if (r != NULL) {
            free(r);
        }
        r = NULL;
    }
    return r;
}

INCLUDE_RODATA("asm/level/nonmatchings/cd", s_ParameterDataRead);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptModeFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptMissionFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptLevelFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptMusicFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptSoundFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptStereoFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptDiffFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptLifeFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptGameFmt);
INCLUDE_RODATA("asm/level/nonmatchings/cd", s_OptPerfectFmt);

extern char s_ParameterDataRead[];
extern char s_OptModeFmt[];
extern char s_OptMissionFmt[];
extern char s_OptLevelFmt[];
extern char s_OptMusicFmt[];
extern char s_OptSoundFmt[];
extern char s_OptStereoFmt[];
extern char s_OptDiffFmt[];
extern char s_OptLifeFmt[];
extern char s_OptGameFmt[];
extern char s_OptPerfectFmt[];

/* Inicia la SPU en caliente (SpuInitHot) y copia de las opciones de la shell lo que usa el nivel (misión y nivel desde
   1, volúmenes, dificultad, vidas, perfect, estéreo y apuntado automático, con modo, juego, vibración y sangre fijos), la
   munición inicial por arma y el resultado del nivel a cero (la munición de cada arma, a -1), e imprime diez
   parámetros (en LEVEL2P, solo g_LevelParams: ni munición ni g_LevelResult). */
#ifndef LEVEL2P
void Level_ReadOptions(void) {
    s32 i;
    s32 mission;
    s32 level;

    /* Parámetros fijos de un jugador y los de la partida elegida en la shell (misión y nivel desde 1, volumen de
       efectos · 42). */
    SpuInitHot();
    g_LevelParams.mode = 0;
    g_LevelParams.game = 1;
    g_LevelParams.vibration = 3;
    g_LevelParams.goreLevel = 0;
    mission = g_GameOpts.mission;
    level = g_GameOpts.level;
    g_LevelParams.mission = mission + 1;
    g_LevelParams.level = level + 1;
    g_LevelParams.music = g_GameOpts.musicVolume;
    g_LevelParams.sound = g_GameOpts.sfxVolume * 0x2A;
    g_LevelParams.difficulty = g_GameOpts.difficulty;
    g_LevelParams.lives = g_GameOpts.lives;
    g_LevelParams.perfect = g_GameOpts.perfect;
    g_LevelParams.stereo = g_GameOpts.sfxStatus == 0;
    g_LevelParams.autoAim = g_GameOpts.p1AutoAim;
    /* Munición inicial de cada arma para esta misión y nivel; el resultado del nivel, a cero (su munición, a -1).
       Después se imprimen diez parámetros (todos menos vibration, goreLevel y autoAim). La función no devuelve nada. */
    for (i = 0; i < 13; i++) {
        g_Weapons[i].ammo = g_GameOpts.mis[mission].lv[level].ammo[i];
        g_LevelResult.weapons[i].ammo = -1;
        g_LevelResult.weapons[i].kills = 0;
    }
    g_LevelResult.numDone = 0;
    g_LevelResult.numObjectives = 0;
    g_LevelResult.complete = 0;
    g_LevelResult.health = 0;
    printf(s_ParameterDataRead);
    printf(s_OptModeFmt, g_LevelParams.mode);
    printf(s_OptMissionFmt, g_LevelParams.mission);
    printf(s_OptLevelFmt, g_LevelParams.level);
    printf(s_OptMusicFmt, g_LevelParams.music);
    printf(s_OptSoundFmt, g_LevelParams.sound);
    printf(s_OptStereoFmt, g_LevelParams.stereo);
    printf(s_OptDiffFmt, g_LevelParams.difficulty);
    printf(s_OptLifeFmt, g_LevelParams.lives);
    printf(s_OptGameFmt, g_LevelParams.game);
    printf(s_OptPerfectFmt, g_LevelParams.perfect);
}
#else
void Level_ReadOptions(void) {
    s32 lv, ms;

    SpuInitHot();
    g_LevelParams.mode = 0;
    g_LevelParams.game = 1;
    ms = g_GameOpts.mission;
    g_LevelParams.vibration = 3;
    g_LevelParams.goreLevel = 0;
    lv = g_GameOpts.level;
    g_LevelParams.mission = ms + 1;
    g_LevelParams.level = lv + 1;
    g_LevelParams.music = g_GameOpts.musicVolume;
    g_LevelParams.sound = g_GameOpts.sfxVolume * 0x2A;
    g_LevelParams.difficulty = g_GameOpts.difficulty;
    g_LevelParams.lives = g_GameOpts.lives;
    g_LevelParams.perfect = g_GameOpts.perfect;
    g_LevelParams.stereo = g_GameOpts.sfxStatus == 0;
    g_LevelParams.autoAim = g_GameOpts.p1AutoAim;
    printf(s_ParameterDataRead);
    printf(s_OptModeFmt, g_LevelParams.mode);
    printf(s_OptMissionFmt, g_LevelParams.mission);
    printf(s_OptLevelFmt, g_LevelParams.level);
    printf(s_OptMusicFmt, g_LevelParams.music);
    printf(s_OptSoundFmt, g_LevelParams.sound);
    printf(s_OptStereoFmt, g_LevelParams.stereo);
    printf(s_OptDiffFmt, g_LevelParams.difficulty);
    printf(s_OptLifeFmt, g_LevelParams.lives);
    printf(s_OptGameFmt, g_LevelParams.game);
    printf(s_OptPerfectFmt, g_LevelParams.perfect);
}
#endif

#ifndef LEVEL2P
ASM_PAD(1);
#endif
