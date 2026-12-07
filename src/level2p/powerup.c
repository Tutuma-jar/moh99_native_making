/* Potenciadores del modo de dos jugadores. */
#include "game.h"

void Powerup_Taken(Obj *obj, PickupCtl *pickup);
Obj *Powerup_Grant(Obj *unused, PickupCtl *pickup, s32 kind);
extern s32 g_pPowerupRefusedText;

/* Cuenta atrás de vida del recogible y al acabar Powerup_Taken. */
void Powerup_Update(Obj *obj) {
    s32 timer;
    PickupCtl *pickup;

    pickup = obj->ctl;
    timer = pickup->timer;
    if (timer != (-1)) {
        s32 timeLeft = timer - 1;

        pickup->timer = timeLeft;
        if (timeLeft == 0) {
            Powerup_Taken(obj, pickup);
        }
    }
}

/* Busca suelo debajo cada 32 tics (Coll_WorldFloorAt y, si no lo encuentra, World_FloorAt por Obj_FloorHeight); al
   encontrarlo se posa 6 por encima de él y sigue con Powerup_Update (que ya corre, la vida cuenta atrás igual). */
void Powerup_UpdateFalling(Obj *obj) {
    if (!((g_TickCount) & 0x1F)) {
        s32 h = ((s32 (*)()) Coll_WorldFloorAt)(&obj->pos, 0, 1, 0, 0, 1);
        s16 a = h;

        if (a != -0x7FFF || (h = ((s32 (*)()) Obj_FloorHeight)(obj, 0), (s16) h != a)) {
            obj->pos.y = (h << 0x10) + 0xFFFA0000;
            obj->onUpdate = Powerup_Update;
            Obj_UpdateMatrix(obj);
            Obj_UpdateBounds(obj);
        }
    }
    Powerup_Update(obj);
}

/* Cuenta atrás de reaparición. Al acabar vuelve a dibujarse y a poder recogerse. */
void Powerup_UpdateHidden(Obj *obj) {
    s32 timeLeft;
    PickupCtl *pickup;

    pickup = obj->ctl;
    timeLeft = pickup->timer - 1;
    pickup->timer = timeLeft;
    if (timeLeft == 0) {
        obj->onUpdate = Powerup_Update;
        obj->onDraw = Obj_DefaultDraw;
        pickup->timer = pickup->life;
        obj->collideMask = OBJ_PLAYER | OBJ_SCENE;
    }
}

/* Texto para el jugador cuando no puede quedarse el potenciador. */
void Powerup_ShowRefused(Obj *unused, Obj *obj, void *unused2, s32 unused3) {
    PlayerCtl *ctl;

    ctl = obj->ctl;
    Text_RemoveById(TEXT_ID_POWERUP);
    Text_AddFading(g_pPowerupRefusedText, 0x8C, 0x12, 0x7F, 0x7F, 0xFF, 1, 0x1E, TEXT_ID_POWERUP, 1 << ctl->pad, 0, 0, 4, 4, 8, 0);
}

/* Texto con el nombre del recogible y su sonido para el jugador `obj`: el que lo toca; en los potenciadores que pasan
   por Powerup_Grant, el que recibe el efecto; con CHEAT_DROPS, en OnTouchDrop y OnTouchSwapAmmo, el dueño. */
void Powerup_Announce(Obj *unused, Obj *obj, PickupCtl *pickup, s32 inList) {
    s32 textX;
    s32 textY;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    Text_RemoveById(TEXT_ID_POWERUP);
    /* Con `inList` (los que entran en la lista de potenciadores, Powerup_Grant), el texto baja y va a la derecha una
       fila por cada potenciador que ya lleva. */
    if (inList != 0) {
        s32 rowOff = (ctl->numPowerups - 1) * 0xA;

        textX = rowOff + 0x8C;
        textY = rowOff + 0x12;
    } else {
        textX = 0x8C;
        textY = 0x12;
    }
    Text_AddFading(pickup->name, textX, textY, 0x7F, 0x7F, 0xFF, 1, 0x96, TEXT_ID_POWERUP, 1 << ctl->pad, 0, 0, 1, 1, 2, 0);
    /* La voz del recogible: las clases 0 a 2 (munición soltada, salud y munición: lo que no es potenciador) a tono
       0x10000, los potenciadores a la mitad. */
    if (pickup->announceSnd >= 0) {
        s32 pitch = 0x8000;

        if ((pickup->kind) < 3U) {
            pitch = 0x10000;
        }
        Sound_Play(0, pickup->announceSnd, obj, 0x20000, 0, pitch, 0x1999, 0, 0, 0, 0);
    }
}

/* Tras recogerlo, o al agotarse su tiempo (Powerup_Update), se borra o se esconde hasta que le toque reaparecer. */
void Powerup_Taken(Obj *obj, PickupCtl *pickup) {
    if (pickup->respawn == -1) {
        Obj_Delete(obj);
        return;
    }
    obj->onUpdate = Powerup_UpdateHidden;
    obj->onDraw = 0;
    pickup->timer = pickup->respawn;
    obj->collideMask = 0;
}

/* 1 si el que lo toca puede recoger (ni muerto ni fuera de juego). */
s32 Powerup_CanTake(Obj *unused, Obj *obj) {
    return (obj->flags & (OBJ_DELETED | OBJ_DEAD | OBJ_BROKEN)) == 0;
}

/* Suma salud hasta 32, el máximo del jugador en LEVEL2P; con la salud llena no se recoge. */
s32 Powerup_OnTouchHealth(Obj *obj, Obj *other) {
    s32 health;
    s32 newHealth;
    PickupCtl *pickup;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    health = other->health;
    if (health == other->maxHealth) {
        return 0;
    }
    pickup = obj->ctl;
    /* Hasta 32 (0x200000) fijo, que es también el maxHealth del jugador (Player_Init). */
    newHealth = health + pickup->u.health;
    if (newHealth > 0x200000) {
        newHealth = 0x200000;
    }
    other->health = newHealth;
    Powerup_Announce(obj, other, pickup, 0);
    Powerup_Taken(obj, pickup);
    return 1;
}

#ifdef PORT
/* Ranura del jugador con el arma w, o -1. */
static s32 Port_SlotOf(PlayerCtl *ctl, s32 w) {
    s32 i;

    for (i = 0; i < NSLOTS(ctl); i++) {
        if (SLOTS(ctl)[i] == w) {
            return i;
        }
    }
    return -1;
}

/* El potenciador de intercambio con un juego de armas por jugador: como el original, ranura a ranura, pero solo entre
   las del mismo arma. */
static void Port_SwapAmmo(PlayerCtl *ctl, PlayerCtl *oc) {
    s32 i;

    for (i = 0; i < NSLOTS(ctl); i++) {
        s32 j = Port_SlotOf(oc, SLOTS(ctl)[i]);
        s16 t;

        if (j < 0) {
            continue;
        }
        t = ctl->clip[i];
        if (ctl->clip[i] < oc->clip[j]) {
            ctl->clip[i] = oc->clip[j];
            oc->clip[j] = t;
        }
        t = ctl->ammo[i];
        if (ctl->ammo[i] < oc->ammo[j]) {
            ctl->ammo[i] = oc->ammo[j];
            oc->ammo[j] = t;
        }
    }
}

/* Lo que se suelta al morir, con un juego de armas por jugador: `slots` lleva el arma (Player_DropPowerup), que va a la
   ranura de quien lo recoge que la tenga; si no la tiene, se pierde. Las entradas vacías hacen lo del original. */
static void Port_DropAmmo(Obj *other, DropCtl *pickup, s32 i) {
    s32 j;

    if (pickup->ammo[i] == 0) {
        Player_AddAmmo(other, pickup->slots[i], 0);
        return;
    }
    j = Port_SlotOf(other->ctl, pickup->slots[i]);
    if (j >= 0) {
        Player_AddAmmo(other, j, pickup->ammo[i]);
    }
}
#endif

/* Da la munición de su clase a la ranura de la partida que tiene esa arma, la lleve o no el jugador (Player_AddAmmo:
   sin ella, la cantidad tal cual). Sin ranura con esa arma, error fatal (2, 8), que no llega a darse: Powerup_InitAmmo
   no crea el recogible. */
s32 Powerup_OnTouchAmmo(Obj *obj, Obj *other) {
    s32 i;
    PickupCtl *ctl;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    ctl = obj->ctl;
    for (i = 0; i < NSLOTS((PlayerCtl *) other->ctl); i++) {
        if (SLOTS((PlayerCtl *) other->ctl)[i] == (s8) ctl->u.ammo.weapon) {
            Player_AddAmmo(other, i, ctl->u.ammo.count);
            break;
        }
    }
    if (i >= NSLOTS((PlayerCtl *) other->ctl)) {
#ifdef PORT
        /* Con un juego de armas por jugador, la munición de un arma que no lleva se queda para el otro. */
        if (g_PortTwoSets) {
            return 0;
        }
#endif
        Fatal_ShowCode(2, 8);
    }
    Powerup_Announce(obj, other, ctl, 0);
    Powerup_Taken(obj, ctl);
    return 1;
}

/* Da la munición de las cuatro armas que llevaba el jugador que lo soltó. */
s32 Powerup_OnTouchDrop(Obj *obj, Obj *other) {
    Obj *obj3;
    DropCtl *pickup;
    u16 i;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj3 = other;
    /* Con el truco, el que se anuncia es el dueño del recogible; si está muerto, se rechaza. La munición va siempre
       al que lo tocó. */
    if (g_GameOpts.cheatsOn & CHEAT_DROPS) {
        s32 hPlayer = pickup->hPlayer;

        obj3 = inl_ObjFromHandle(hPlayer);
    }
    if (obj3->flags & (OBJ_DEAD | OBJ_BROKEN)) {
        Powerup_ShowRefused(obj, other, pickup, 1);
        return 0;
    }
    for (i = 0; i < 4; i++) {
#ifdef PORT
        if (g_PortTwoSets) {
            Port_DropAmmo(other, pickup, i);
            continue;
        }
#endif
        Player_AddAmmo(other, pickup->slots[i], pickup->ammo[i]);
    }
    Powerup_Announce(obj, obj3, (PickupCtl *) pickup, 0);
    Powerup_Taken(obj, (PickupCtl *) pickup);
    return 1;
}

/* Recoge el potenciador de cadencia de tiro: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchFireRate(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_FIRE_RATE);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de talón de Aquiles: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchAchilles(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_ACHILLES);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de balas que rebotan: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchRicochet(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_RICOCHET);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de más daño: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchDamageUp(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_DAMAGE_UP);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de menos daño: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchDamageDown(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_DAMAGE_DOWN);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de caída lenta: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchAir(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_AIR);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Potenciador que roba munición: por cada arma, el que lo recoge (o, con el truco de soltar, su dueño) se queda con
   el cargador y la reserva mayores de los dos y el otro con los menores; quien se queda sin el arma en la mano la
   guarda. Con el truco, el original pasa el objeto que lo tocó con el bloque del dueño a Player_HolsterWeapon y
   Player_UpdateAmmoText. */
s32 Powerup_OnTouchSwapAmmo(Obj *obj, Obj *player) {
    Obj *me;
    Obj *other;
    PlayerCtl *ctl;
    PlayerCtl *oc;
    PickupCtl *pickup;
    s32 i;

    if (Powerup_CanTake(obj, player) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    me = player;
    if (g_GameOpts.cheatsOn & CHEAT_DROPS) {
        s32 hPlayer = pickup->hPlayer;

        me = inl_ObjFromHandle(hPlayer);
    }
    if (me->flags & (OBJ_DEAD | OBJ_BROKEN)) {
        Powerup_ShowRefused(obj, player, pickup, 1);
        return 0;
    }
    if (me == g_pPlayerObj) {
        other = g_pPlayerObj2;
    } else {
        other = g_pPlayerObj;
    }
    i = 0;
    ctl = me->ctl;
    oc = other->ctl;
#ifdef PORT
    if (g_PortTwoSets) {
        Port_SwapAmmo(ctl, oc);
        i = g_SlotCount;
    }
#endif
    for (; i < g_SlotCount; i++) {
        s16 t = ctl->clip[i];

        if (ctl->clip[i] < oc->clip[i]) {
            ctl->clip[i] = oc->clip[i];
            oc->clip[i] = t;
        }
        t = ctl->ammo[i];
        if (ctl->ammo[i] < oc->ammo[i]) {
            ctl->ammo[i] = oc->ammo[i];
            oc->ammo[i] = t;
        }
    }
    if (ctl->ammo[ctl->slot] == -1) {
        Player_HolsterWeapon(player, ctl);
    } else {
        Player_UpdateAmmoText(player, ctl);
    }
    if (oc->ammo[oc->slot] == -1) {
        Player_HolsterWeapon(other, oc);
    } else {
        Player_UpdateAmmoText(other);
    }
    Powerup_Announce(obj, me, pickup, 0);
    Powerup_Taken(obj, pickup);
    return 1;
}

/* Recoge el potenciador de rival parado: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchFreeze(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_FREEZE);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de rival lento: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchSlow(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_SLOW);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de controles al revés: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchReverse(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_REVERSE);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de controles al azar: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchRandom(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_RANDOM);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de empujón: Powerup_Grant se lo da al rival del dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchForce(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_FORCE);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Recoge el potenciador de transporte: Powerup_Grant se lo da al dueño del recogible;
   con sus 4 ranuras ocupadas por otras clases, Powerup_ShowRefused al que lo toca y no se recoge. */
s32 Powerup_OnTouchBlink(Obj *obj, Obj *other) {
    PickupCtl *pickup;
    Obj *obj2;

    if (Powerup_CanTake(obj, other) == 0) {
        return 0;
    }
    pickup = obj->ctl;
    obj2 = Powerup_Grant(other, pickup, POWER_BLINK);
    if (obj2 != NULL) {
        Powerup_Announce(obj, obj2, pickup, 1);
        Powerup_Taken(obj, pickup);
        return 1;
    }
    Powerup_ShowRefused(obj, other, pickup, 1);
    return 0;
}

/* Salud que da el recogible según su clase (32 >> (8 - param)); no caduca (vida -1). */
void Powerup_InitHealth(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;

    pickup->life = -1;
    kind = &g_PickupKinds[pickup->index];
    pickup->u.health = 0x200000 >> (8 - kind->param);
}

/* Munición y arma del recogible según su clase; no caduca (vida -1). Si el arma no está en las ranuras de la partida,
   vida 0: no se crea. */
void Powerup_InitAmmo(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i;
    s8 param;

    pickup->life = -1;
    kind = &g_PickupKinds[pickup->index];
    param = kind->param;
    for (i = 0; i < g_SlotCount; i++) {
        if (g_SlotWeapons[i] == param) {
            pickup->u.ammo.weapon = kind->param;
            pickup->u.ammo.count = kind->ammo;
            return;
        }
    }
#ifdef PORT
    for (i = 0; g_PortTwoSets && i < g_PortSlotCount2; i++) {
        if (g_PortSlotWeapons2[i] == param) {
            pickup->u.ammo.weapon = kind->param;
            pickup->u.ammo.count = kind->ammo;
            return;
        }
    }
#endif
    pickup->life = 0;
    pickup->respawn = -1;
}

/* Sin datos propios (lo que suelta un jugador al morir). */
void Powerup_InitDrop(void) {
}

/* Datos del potenciador de cadencia de tiro (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitFireRate(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de talón de Aquiles: solo la duración. */
void Powerup_InitAchilles(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x4B0;
}

/* Datos del potenciador de balas que rebotan: solo la duración. */
void Powerup_InitRicochet(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x708;
}

/* Datos del potenciador de más daño (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitDamageUp(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de menos daño del rival (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitDamageDown(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de caída lenta (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitAir(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de cambio de munición: ninguno (no dura). */
void Powerup_InitSwapAmmo(void) {
}

/* Datos del potenciador de rival parado: solo la duración. */
void Powerup_InitFreeze(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x258;
}

/* Datos del potenciador de rival lento (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitSlow(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de controles al revés: solo la duración. */
void Powerup_InitReverse(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x258;
}

/* Datos del potenciador de controles al azar: solo la duración. */
void Powerup_InitRandom(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x258;
}

/* Datos del potenciador de empujón (duración y parámetro de la tabla g_PickupKinds). */
void Powerup_InitForce(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i = pickup->index;

    pickup->u.fx.time = 0x4B0;
    kind = &g_PickupKinds[i];
    pickup->u.fx.param = kind->param;
}

/* Datos del potenciador de transporte: solo la duración. */
void Powerup_InitBlink(s32 unused, PickupCtl *pickup) {
    pickup->u.fx.time = 0x708;
}

/* Pone la munición del arma de su clase en la tabla de armas; el recogible no se crea (vida 0). */
void Powerup_InitWeaponAmmo(s32 unused, PickupCtl *pickup) {
    PickupKind *kind;
    s32 i;
    s8 param;
    s32 n;

    pickup->life = 0;
    pickup->respawn = -1;
    kind = &g_PickupKinds[pickup->index];
    n = g_SlotCount;
    param = kind->param;
    for (i = 0; i < n; i++) {
        if (g_SlotWeapons[i] == param) {
            g_Weapons[g_SlotWeapons[i]].ammo = kind->ammo;
            return;
        }
    }
#ifdef PORT
    for (i = 0; g_PortTwoSets && i < g_PortSlotCount2; i++) {
        if (g_PortSlotWeapons2[i] == param) {
            g_Weapons[(s8) param].ammo = kind->ammo;
            return;
        }
    }
#endif
}

INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_WaitingForOpponent);

/* Al morir un jugador suelta un recogible donde cayó. */
s32 Player_DropPowerup(Obj *obj) {
    EntityDefPickup t;
    Obj *pickup;
    PlayerCtl *ctl = obj->ctl;

    /* Con el truco de recogibles, un potenciador al azar (de 1 a 3 posibilidades de 32 cada uno, y 1 la munición); si
       no, la munición que llevaba. */
    if (g_GameOpts.cheatsOn & CHEAT_DROPS) {
        switch (rand() & 0x1F) {
        case 0:
        case 14:
            t.kind = PICKUP_FIRE_RATE;
            break;
        case 1:
        case 15:
            t.kind = PICKUP_ACHILLES;
            break;
        case 2:
        case 16:
        case 27:
            t.kind = PICKUP_RICOCHET;
            break;
        case 3:
        case 17:
        case 20:
            t.kind = PICKUP_DAMAGE_UP;
            break;
        case 4:
        case 18:
            t.kind = PICKUP_DAMAGE_DOWN;
            break;
        case 5:
        case 19:
        case 28:
            t.kind = PICKUP_AIR;
            break;
        case 6:
            t.kind = PICKUP_SWAP_AMMO;
            break;
        case 7:
        case 21:
            t.kind = PICKUP_FREEZE;
            break;
        case 8:
        case 22:
        case 29:
            t.kind = PICKUP_SLOW;
            break;
        case 9:
        case 23:
            t.kind = PICKUP_REVERSE;
            break;
        case 10:
        case 24:
        case 31:
            t.kind = PICKUP_RANDOM;
            break;
        case 11:
        case 25:
            t.kind = PICKUP_FORCE;
            break;
        case 12:
        case 26:
        case 30:
            t.kind = PICKUP_BLINK;
            break;
        default:
            t.kind = PICKUP_DROP;
            break;
        }
    } else {
        t.kind = PICKUP_DROP;
    }
    setVector(&t.hdr.pos, obj->pos.x >> 16, obj->pos.y >> 16, obj->pos.z >> 16);
    t.offscreen = 0;
    t.offscreenFrames = 0;
    t.hdr.var18 = 0;
    t.hdr.respawns = 0;
    /* Dueño del recogible: el otro jugador la primera vez; después va alternando, muera quien muera (la combinación
       de PlayerApplyOptions lo pone en el otro antes, así que es para el que lo suelta). Con el truco, el modelo dice de
       quién es. */
    if (g_pDropOwner != NULL) {
        g_pDropOwner = (g_pDropOwner == g_pPlayerObj) ? g_pPlayerObj2 : g_pPlayerObj;
    } else {
        g_pDropOwner = (obj == g_pPlayerObj) ? g_pPlayerObj2 : g_pPlayerObj;
    }
    if (g_GameOpts.cheatsOn & CHEAT_DROPS) {
        if (g_pDropOwner == g_pPlayerObj) {
            pickup = Pickup_Create(&t, t.kind, 0x7FC2236C, obj);
        } else {
            pickup = Pickup_Create(&t, t.kind, 0xE6CB72D6, obj);
        }
    } else {
        pickup = Pickup_Create(&t, t.kind, -1, obj);
    }
    ObjList_InsertAfterCamera(pickup);
    {
        Obj *owner = g_pDropOwner;
        DropCtl *qq = pickup->ctl;
        *(Entity **) &pickup->entity = NULL;
        Handle_Set(&qq->hPlayer, owner);
    }
    /* La munición: la de reserva más la del cargador de cada arma que tenía. */
    if (t.kind == PICKUP_DROP) {
        u16 i;
        DropCtl *qc = pickup->ctl;

        for (i = 0; i < ((u16) NSLOTS(ctl)); i++) {
            if (ctl->ammo[i] + ctl->clip[i] > 0) {
                qc->ammo[i] = ctl->ammo[i] + ctl->clip[i];
                qc->slots[i] = i;
#ifdef PORT
                /* Con un juego de armas por jugador, el arma en vez de la ranura (Port_DropAmmo). */
                if (g_PortTwoSets) {
                    qc->slots[i] = SLOTS(ctl)[i];
                }
#endif
            } else {
                qc->ammo[i] = 0;
                qc->slots[i] = 0;
            }
        }
        for (; i < 4; i++) {
            qc->ammo[i] = 0;
            qc->slots[i] = 0;
        }
    }
    return (s32) pickup;
}

/* Textos de los potenciadores activos del jugador. El que se acaba se va apagando. */
void Powerups_ShowList(Obj *obj) {
    PlayerCtl *ctl;
    s32 x;
    s32 y;
    s16 textId;
    s16 i;

    ctl = obj->ctl;
    x = 0x50;
    y = 0x12;
    textId = (ctl->pad + TEXT_ID_POWERUPS) & 0xFF;
    Text_RemoveById(textId);
    for (i = 0; i < ctl->numPowerups; i++, y += 10) {
        s16 time = ctl->powerups[i].time;

        /* Los pausados (tiempo negativo: el rival está muerto, Powerups_Pause) en gris; los que se acaban (200 fotogramas o menos) se apagan; el resto, claros. */
        if (time < 0) {
            Text_Add(ctl->powerups[i].name, x, y, 0x20, 0x20, 0x20, 0, -1, textId, 1 << ctl->pad, 0);
        } else if (time < 0xC9) {
            Text_AddFading(ctl->powerups[i].name, x, y, time & 0xFF, time & 0xFF, time & 0xFF, 1, time, textId,
                           1 << ctl->pad, 0, 0, 1, 1, 1, 0);
        } else {
            Text_Add(ctl->powerups[i].name, x, y, 0xC8, 0xC8, 0xC8, 0, -1, textId, 1 << ctl->pad, 0);
        }
        x += 10;
    }
}

INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupFir);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupAch);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupRfl);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupDmx);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupDmd);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupAir);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupFrz);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupSlw);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupRev);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupRnd);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupFrc);
INCLUDE_RODATA("asm/level2p/nonmatchings/powerup", s_PowerupBlk);

extern char s_PowerupFir[];
extern char s_PowerupAch[];
extern char s_PowerupRfl[];
extern char s_PowerupDmx[];
extern char s_PowerupDmd[];
extern char s_PowerupAir[];
extern char s_PowerupFrz[];
extern char s_PowerupSlw[];
extern char s_PowerupRev[];
extern char s_PowerupRnd[];
extern char s_PowerupFrc[];
extern char s_PowerupBlk[];

/* Apunta un potenciador en una de las 4 ranuras del jugador al que afecta, con su duración y su nombre: el dueño del
   recogible (PickupCtl.hPlayer, no el que lo toca) o, en los que perjudican, su rival. Si ya tiene uno de esa clase, lo
   refresca en su ranura; NULL si no lo tiene y las 4 están ocupadas. Si alguno de los dos está muerto, el tiempo
   queda pausado (negativo, como en Powerups_Pause). Redibuja la lista. */
Obj *Powerup_Grant(Obj *unused, PickupCtl *pickup, s32 kind) {
    Obj *p;
    PlayerCtl *ctl;
    s16 i;
    Obj *q;

    switch (kind) {
    case POWER_FIRE_RATE:
    case POWER_ACHILLES:
    case POWER_RICOCHET:
    case POWER_DAMAGE_UP:
    case POWER_AIR:
    case POWER_SWAP_AMMO:
    case POWER_BLINK:
    default:
        p = inl_ObjFromHandle(pickup->hPlayer);
        break;
    case POWER_DAMAGE_DOWN:
    case POWER_FREEZE:
    case POWER_SLOW:
    case POWER_REVERSE:
    case POWER_RANDOM:
    case POWER_FORCE:
        if (Handle_IsObject(&pickup->hPlayer, &g_pPlayerObj) != 0) {
            p = g_pPlayerObj2;
        } else {
            p = g_pPlayerObj;
        }
        break;
    }
    ctl = p->ctl;
    for (i = 0; i < ctl->numPowerups; i++) {
        if (ctl->powerups[i].kind == kind) {
            break;
        }
    }
    if (i >= 4) {
        return NULL;
    }
    ctl->powerups[i].kind = kind;
    switch (kind) {
    case POWER_FIRE_RATE:
        ctl->powerFlags |= POWER_BIT(POWER_FIRE_RATE);
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->fireShift = pickup->u.fx.param;
        strcpy(ctl->powerups[i].name, s_PowerupFir);
        break;
    case POWER_ACHILLES:
        ctl->powerFlags |= POWER_BIT(POWER_ACHILLES);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupAch);
        break;
    case POWER_RICOCHET:
        ctl->powerFlags |= POWER_BIT(POWER_RICOCHET);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupRfl);
        break;
    case POWER_DAMAGE_UP:
        ctl->powerFlags |= POWER_BIT(POWER_DAMAGE_UP);
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->damageUpShift = pickup->u.fx.param;
        strcpy(ctl->powerups[i].name, s_PowerupDmx);
        break;
    case POWER_DAMAGE_DOWN:
        ctl->powerFlags |= POWER_BIT(POWER_DAMAGE_DOWN);
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->damageDownShift = pickup->u.fx.param;
        strcpy(ctl->powerups[i].name, s_PowerupDmd);
        break;
    case POWER_AIR:
        ctl->powerFlags |= POWER_BIT(POWER_AIR);
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->airParam = pickup->u.fx.param;
        strcpy(ctl->powerups[i].name, s_PowerupAir);
        break;
    case POWER_FREEZE:
        ctl->powerFlags |= POWER_BIT(POWER_FREEZE);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupFrz);
        break;
    case POWER_SLOW:
        ctl->powerFlags |= POWER_BIT(POWER_SLOW);
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->slowShift = pickup->u.fx.param;
        strcpy(ctl->powerups[i].name, s_PowerupSlw);
        break;
    case POWER_REVERSE:
        CtlLoadSchemeAltered(ctl->pad, ctl->ctlScheme, ctl->ctlInvert, 1);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupRev);
        break;
    case POWER_RANDOM:
        CtlLoadSchemeAltered(ctl->pad, ctl->ctlScheme, ctl->ctlInvert, 2);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupRnd);
        break;
    case POWER_FORCE:
        ctl->powerups[i].time = pickup->u.fx.time;
        ctl->powerFlags |= POWER_BIT(POWER_FORCE);
        SetPushDir((rand() & 3) + 2);
        strcpy(ctl->powerups[i].name, s_PowerupFrc);
        break;
    case POWER_BLINK:
        ctl->powerFlags |= POWER_BIT(POWER_BLINK);
        ctl->powerups[i].time = pickup->u.fx.time;
        strcpy(ctl->powerups[i].name, s_PowerupBlk);
        break;
    }
    if (i == ctl->numPowerups) {
        ctl->numPowerups++;
    }
    if (p == g_pPlayerObj) {
        q = g_pPlayerObj2;
    } else {
        q = g_pPlayerObj;
    }
    if ((p->flags & (OBJ_DEAD | OBJ_BROKEN)) || (q->flags & (OBJ_DEAD | OBJ_BROKEN))) {
        ctl->powerups[i].time = -ctl->powerups[i].time;
    }
    Powerups_ShowList(p);
    return p;
}

/* Se acaba el potenciador `kind`: deshace su efecto. */
void Powerup_Expire(Obj *obj, PlayerCtl *ctl, s32 kind) {
    Obj *o;

    switch (kind) {
    case POWER_FIRE_RATE:
        ctl->powerFlags &= ~POWER_BIT(POWER_FIRE_RATE);
        break;
    case POWER_ACHILLES:
        ctl->powerFlags &= ~POWER_BIT(POWER_ACHILLES);
        break;
    case POWER_RICOCHET:
        ctl->powerFlags &= ~POWER_BIT(POWER_RICOCHET);
        break;
    case POWER_DAMAGE_UP:
        ctl->powerFlags &= ~POWER_BIT(POWER_DAMAGE_UP);
        break;
    case POWER_DAMAGE_DOWN:
        ctl->powerFlags &= ~POWER_BIT(POWER_DAMAGE_DOWN);
        break;
    case POWER_AIR:
        ctl->powerFlags &= ~POWER_BIT(POWER_AIR);
        break;
    case POWER_FREEZE:
        ctl->powerFlags &= ~POWER_BIT(POWER_FREEZE);
        break;
    case POWER_SLOW:
        ctl->powerFlags &= ~POWER_BIT(POWER_SLOW);
        break;
    /* Los mandos invertidos o al azar vuelven al esquema del jugador. */
    case POWER_REVERSE:
    case POWER_RANDOM:
        CtlLoadSchemeAltered(ctl->pad, ctl->ctlScheme, ctl->ctlInvert, 0);
        break;
    /* El empuje se apaga solo si el otro no lo tiene también. */
    case POWER_FORCE:
        ctl->powerFlags &= ~POWER_BIT(POWER_FORCE);
        o = obj == g_pPlayerObj ? g_pPlayerObj2 : g_pPlayerObj;
        if (!(((PlayerCtl *) o->ctl)->powerFlags & POWER_BIT(POWER_FORCE))) {
            SetPushDir(0);
        }
        break;
    case POWER_BLINK:
        ctl->powerFlags &= ~POWER_BIT(POWER_BLINK);
        break;
    }
}

RODATA_PAD(1);

/* Las duraciones de los potenciadores del jugador pasan a negativo y dejan de contar (Player_StartDeath la llama con el
 * rival del que muere). */
void Powerups_Pause(Obj *obj, void *unused) {
    PlayerCtl *ctl = obj->ctl;
    s16 i = 0;
    s32 any = 0;

    if (ctl->numPowerups > 0) {
        do {
            if (ctl->powerups[i].time > 0) {
                ctl->powerups[i].time = -ctl->powerups[i].time;
                any = 1;
            }
            i++;
        } while (i < ctl->numPowerups);
    }
    if (any) {
        Powerups_ShowList(obj);
    }
}

void Powerups_ShowList(Obj *obj);

/* Al reaparecer el jugador las duraciones vuelven a contar. */
void Powerups_Resume(Obj *obj) {
    PlayerCtl *ctl;
    s16 i;
    s32 flip;

    ctl = obj->ctl;
    flip = 0;
    for (i = 0; i < ctl->numPowerups; i++) {
        if (ctl->powerups[i].time < 0) {
            ctl->powerups[i].time = -ctl->powerups[i].time;
            flip = 1;
        }
    }
    if (flip) {
        Powerups_ShowList(obj);
    }
}

void Powerups_ShowList(Obj *obj);

/* Descuenta la duración de cada potenciador que corre (los pausados, de tiempo negativo, no) y quita los que acaban o,
   con `flag`, todos los que corren. */
void Powerups_Update(Obj *obj, s32 flag) {
    PlayerCtl *ctl;
    s16 i;
    s32 any;

    ctl = obj->ctl;
    any = 0;
    i = 0;
    while (i < ctl->numPowerups) {
        if (ctl->powerups[i].time >= 0) {
            s16 time = --ctl->powerups[i].time;

            /* Al acabarse (o con `flag`, todos los que corren), se deshace su efecto y el último ocupa su hueco; a 200
               del final la lista se redibuja para empezar a apagarlo. */
            if (flag != 0 || time == 0) {
                any = 1;
                Powerup_Expire(obj, ctl, ctl->powerups[i].kind);
                ctl->powerups[i] = ctl->powerups[(--ctl->numPowerups)];
                i--;
            } else if (time == 200) {
                Powerups_ShowList(obj);
            }
        }
        i++;
    }
    if (any) {
        Powerups_ShowList(obj);
    }
}
