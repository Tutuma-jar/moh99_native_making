/* Macros y funciones inline que se usan en más de un módulo. */

/* Añade `node` al final de una lista doble. */
#define LIST_APPEND(head, tail, node) \
    do { \
        if ((tail) == NULL) { \
            head = node; \
        } else { \
            (tail)->next = node; \
            (node)->prev = tail; \
        } \
        (tail) = node; \
    } while (0)

/* Saca `node` de una lista doble. */
#define LIST_REMOVE(head, tail, node) \
    if ((node)->next != NULL) { \
        (node)->next->prev = (node)->prev; \
        if ((node)->prev != NULL) { \
            (node)->prev->next = (node)->next; \
        } \
    } \
    if ((node)->prev != NULL) { \
        (node)->prev->next = (node)->next; \
        if ((node)->next != NULL) { \
            (node)->next->prev = (node)->prev; \
        } \
    } \
    if ((node) == (head)) { \
        (head) = (node)->next; \
    } \
    if ((node) == (tail)) { \
        (tail) = (node)->prev; \
    }

/* 1 si el botón lógico `n` se acaba de pulsar (y consume la pulsación). */
#define PadHit(n) ((u8) Pad_Pressed(n))

/* 1 si se acaba de pulsar cualquiera de los dos botones lógicos. */
static inline s32 Any(s32 a, s32 b) {
    s32 r;

    r = 0;
    if (PadHit(a) || PadHit(b)) {
        r = 1;
    }
    return r;
}

/* 1 si se acaba de pulsar cualquiera de los cuatro. */
static inline s32 Any4(s32 a, s32 b, s32 c, s32 d) {
    s32 r;

    r = 0;
    if (PadHit(a) || PadHit(b) || PadHit(c) || PadHit(d)) {
        r = 1;
    }
    return r;
}

/* Ayudantes en línea del original (búsqueda en listas de menú y comparación sin mayúsculas). */

/* Compara sin distinguir mayúsculas y devuelve -1, 0 o 1 (`a` NULL: -1; `b` NULL: 1). */
static inline s32 StrCmpNoCase(char *a, u8 *b) {
    s32 r;
    s32 i;
    u8 ca;
    u8 cb;

    r = 0;
    i = r;
    if (a == NULL) {
        return -1;
    }
    if (b == NULL) {
        return 1;
    }
    if (a[i] != 0) {
        do {
            ca = tolower(a[i]);
            cb = tolower(b[i]);
            if (ca > cb) {
                r = 1;
                break;
            }
            if (cb > ca) {
                r = -1;
                break;
            }
            r = 0;
            i++;
        } while (a[i] != 0);
    }
    if (b[i] != 0) {
        r = -1;
    }
    return r;
}

/* Pantalla de la lista global por su nombre (NULL si no está). */
static inline Menu *FindMenuByName(char *name) {
    Menu *q;

    if (name == NULL) {
        return NULL;
    }
    q = g_pMenuFirst;
    while (1) {
        if (q == NULL) {
            break;
        }
        if (StrCmpNoCase(q->name, name) == 0) {
            return q;
        }
        q = q->next;
    }
    return NULL;
}

/* Pone la pantalla actual. */
static inline void SetCurMenu(Menu *menu) {
    g_pCurMenu = menu;
}

/* Elemento de una pantalla por su nombre (NULL si no está). */
static inline MenuItem *FindItemByName(Menu *m, char *name) {
    MenuItem *q;

    q = m->first;
    while (1) {
        if (q == NULL) {
            break;
        }
        if (StrCmpNoCase(q->name, name) == 0) {
            return q;
        }
        q = q->next;
    }
    return NULL;
}

/* Elemento de una pantalla por su id (NULL si no hay tantos). */
static inline MenuItem *FindItemById(Menu *list, s32 id) {
    MenuItem *p;

    if (list == NULL) {
        return NULL;
    }
    if (id < 0 || id > list->count - 1) {
        return NULL;
    }
    for (p = list->first; p != NULL; p = p->next) {
        if (p->id == id) {
            break;
        }
    }
    return p;
}

/* Opción (imagen) de un elemento por su índice (NULL si no está). */
static inline MenuImage *FindOption(MenuItem *list, s32 id) {
    MenuImage *p;

    if (list == NULL) {
        return NULL;
    }
    if (id < 0 || id > list->optionCount - 1) {
        return NULL;
    }
    for (p = list->firstOption; p != NULL; p = p->next) {
        if (p->index == id) {
            return p;
        }
    }
    return NULL;
}

/* Opción de un elemento cuya etiqueta (`w`) vale `tag`. */
static inline MenuImage *FindOptionByTag(MenuItem *m, s32 tag) {
    MenuImage *p;

    if (m == NULL) {
        return NULL;
    }
    for (p = m->firstOption; p != NULL; p = p->next) {
        if (p->w == tag) {
            return p;
        }
    }
    return NULL;
}

/* Lee un guion .sst del .rsc global y crea su pantalla. Si no encuentra el nombre, Rsc_Find no escribe `idx` y se
   lee sin iniciar (así en el original). */
static inline void Menu_ParseRsc(char *name) {
    s32 idx;

#ifdef PORT
    /* Puerto nativo: el orden en que se evalúan los argumentos no está definido. gcc de MIPS hace antes Rsc_Find; clang
       en x86, al revés, y leería el idx de la llamada anterior (y con él el tamaño de otro guion). */
    s32 data = (s32) Rsc_Find(g_pGlobalRsc, name, &idx);

    Menu_Parse(data, g_pGlobalRsc->entries[idx].size);
#else
    Menu_Parse((s32) Rsc_Find(g_pGlobalRsc, name, &idx), g_pGlobalRsc->entries[idx].size);
#endif
}

/* Pone la función de sonido en las pistas de los actores de la pantalla. */
static inline void Menu_SetSoundFn(Menu *menu, void *fn) {
    MenuActor *r;

    for (r = menu->firstActor; r != NULL; r = r->next) {
        if (r->track != NULL) {
            r->track->onSound = fn;
        }
    }
}

/* Activa los manejadores que la creadora de la pantalla haya puesto. */
static inline void Menu_EnableHandlers(Menu *menu) {
    if (menu->onEnter != NULL) {
        menu->enterPending = 1;
    }
    if (menu->onLeave != NULL) {
        menu->leavePending = 1;
    }
    if (menu->onDraw != NULL) {
        menu->drawOn = 1;
    }
    if (menu->onUpdate != NULL) {
        menu->updateOn = 1;
    }
    if (menu->onInput != NULL) {
        menu->inputOn = 1;
    }
    if (menu->onCommand != NULL) {
        menu->commandOn = 1;
    }
}

/* Lleva el cursor de la pantalla al siguiente elemento habilitado (da la vuelta) y copia su id a `pSel`. */
static inline void Next(Menu *m) {
    MenuItem *q;
    s32 i;

    if (m != NULL && m->first != NULL) {
        q = m->cur;
        for (i = 0; i < m->count;) {
            q = q->next;
            if (q == NULL) {
                q = m->first;
            }
            i++;
            if (q->disabled == 0) {
                m->cur = q;
                if (m->pSel != NULL) {
                    *m->pSel = q->id;
                }
                break;
            }
        }
    }
}

/* Lleva el cursor de la pantalla al anterior elemento habilitado (da la vuelta) y copia su id a `pSel`. */
static inline void Prev(Menu *m) {
    MenuItem *q;
    s32 i;

    if (m != NULL && m->last != NULL) {
        q = m->cur;
        for (i = 0; i < m->count;) {
            q = q->prev;
            if (q == NULL) {
                q = m->last;
            }
            i++;
            if (q->disabled == 0) {
                m->cur = q;
                if (m->pSel != NULL) {
                    *m->pSel = q->id;
                }
                break;
            }
        }
    }
}

/* Pasa el elemento a su opción anterior habilitada (da la vuelta). */
static inline void Left(MenuItem *q) {
    MenuImage *v;
    s32 i;

    if (q == NULL) {
        return;
    }
    if (q->lastOption != NULL) {
        v = q->option;
        for (i = 0; i < q->optionCount;) {
            v = v->prev;
            if (v == NULL) {
                v = q->lastOption;
            }
            i++;
            if (v->disabled == 0) {
                q->option = v;
                if (q->pOption != NULL) {
                    *q->pOption = v->index;
                }
                return;
            }
        }
    }
    if (q->curModel != NULL) {
        MenuModel *t = q->curModel->prev;

        q->curModel = t;
        if (t == NULL) {
            q->curModel = q->lastModel;
        }
    }
    if (q->pModel != NULL) {
        *q->pModel = q->curModel->index;
    }
    if (q->curBox != NULL) {
        MenuBox *t = q->curBox->prev;

        q->curBox = t;
        if (t == NULL) {
            q->curBox = q->lastBox;
        }
    }
}

/* Pasa el elemento a su opción siguiente habilitada (da la vuelta). */
static inline void Right(MenuItem *q) {
    MenuImage *v;
    s32 i;

    if (q == NULL) {
        return;
    }
    if (q->firstOption != NULL) {
        v = q->option;
        for (i = 0; i < q->optionCount;) {
            v = v->next;
            if (v == NULL) {
                v = q->firstOption;
            }
            i++;
            if (v->disabled == 0) {
                q->option = v;
                if (q->pOption != NULL) {
                    *q->pOption = v->index;
                }
                return;
            }
        }
    }
    if (q->pOption != NULL) {
        *q->pOption = q->option->index;
    }
    if (q->curModel != NULL) {
        MenuModel *t = q->curModel->next;

        q->curModel = t;
        if (t == NULL) {
            q->curModel = q->firstModel;
        }
    }
    if (q->pModel != NULL) {
        *q->pModel = q->curModel->index;
    }
    if (q->curBox != NULL) {
        MenuBox *t = q->curBox->next;

        q->curBox = t;
        if (t == NULL) {
            q->curBox = q->firstBox;
        }
    }
}

/* Lanza el sonido `idx` del banco en una voz libre. */
static inline void PlaySfx(ScreenData *scr, s32 idx) {
    SfxBank *o;
    s32 r;

    o = scr->sfx;
    if (o == NULL) {
        g_SndError = -2;
        return;
    }
    r = Sfx_AllocVoice();
    g_SfxLastVoice = r;
    o->voices[idx] = r;
    Sfx_KeyOn(o->slot, idx, r, o->volL, o->volR, o->pitchScale, o->pitchRandom);
}

/* POLY_FT4 de la cifra k del número j en el búfer cuyo desplazamiento es `buf` (bloque de trabajo de las evaluaciones). */
#define PRIM_AT(w, buf, j, k) ((POLY_FT4 *) ((u8 *) (w) + (buf) + (j) * 0xF0 + (k) * 0x28))
