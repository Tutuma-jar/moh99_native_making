/* Puerto nativo: la vista con el ratón, como en los shooters de PC (port/crates/moh/src/mouse.rs; MOH_MOUSE=1 o F2).
 * Sustituye a los ejes de giro y cabeceo del mando en Player_Control: la mira se queda en su sitio de reposo y es la
 * vista la que gira, sin volver sola al centro. Apuntando, el ratón va más despacio para afinar (la mitad; con la mira
 * telescópica, un sexto) y el cuerpo sigue clavado como en el juego. Lo demás (andar, apuntar, disparar…) es el
 * juego tal cual: el motor pasa las teclas a los botones que el esquema de control usa para cada cosa.
 * Lo incluyen src/level/player.c y src/level2p/player.c, solo con PORT. */

/* Lo que se ha movido el ratón desde la última vez, ya en unidades de ángulo (16.16), si el modo ratón está puesto
 * para el mando `pad`; si no, 0. */
s32 port_mouse_look(s32 pad, s32 *dx, s32 *dy);

/* Después de girar: por cuánto se dividió el movimiento y el cabeceo que quedó (para que el motor gire cada imagen con
 * lo que el ratón se ha movido desde entonces, sin esperar al juego). */
void port_mouse_seen(s32 div, s32 pitch);

/* La mira en reposo: en LEVEL2P, la de su vista (media pantalla, o entera con la pantalla propia). */
#ifdef LEVEL2P
#define PORT_CROSS_Y(full, half) VIEW_H2(full, half)
#else
#define PORT_CROSS_Y(full, half) (full)
#endif

static void Player_MouseLook(Obj *obj, PlayerCtl *ctl, CameraCtl *cam, s32 dx, s32 dy) {
    u32 mode = ctl->ctlMode;
    s32 lim = 0x02AA0000;
    s32 pitch;

    if (mode != ctl->ctlModePrev) {
        ctl->flags &= ~PL_ON_ENEMY;
        ctl->flags &= ~PL_ENEMY_FAR;
        obj->spin.y = 0;
        obj->spin.x = 0;
    }
    /* La mira, quieta en su sitio (la del lanzacohetes, más a la derecha y arriba, como en el juego). */
    ctl->aimYaw = 0;
    ctl->aimPitch = 0;
    if (mode == CMODE_AIM_ROCKET) {
        ctl->crossX = 0x10E;
        ctl->crossY = PORT_CROSS_Y(0x73, 0x37);
    } else {
        ctl->crossX = 0x100;
        ctl->crossY = PORT_CROSS_Y(0x83, 0x47);
    }
    s32 div = 1;

    if (ctl->flags & PL_SCOPE_MASK) {
        div = 6;
    } else if (mode < CMODE_AIM_SNIPER) {
        div = 2;
    }
    dx /= div;
    dy /= div;
    ctl->yaw += dx;
    pitch = ctl->pitch - dy;
    if (pitch > lim) {
        pitch = lim;
    }
    if (pitch < -lim) {
        pitch = -lim;
    }
    if (mode < CMODE_AIM_SNIPER) {
        /* Apuntando con la mira móvil: el cuerpo gira con la vista, como cuando la mira llega al borde. */
        obj->rot.y += dx;
        obj->rot.x += pitch - ctl->pitch;
        ctl->pitch = pitch;
        Player_AimCamera(obj, ctl, cam);
        Player_UpdateAim(obj, ctl);
    } else {
        ctl->pitch = pitch;
        if (mode - 7 < 2) {
            Player_UpdateAim(obj, ctl);
        } else {
            obj->rot.x = ctl->pitch;
            obj->rot.y = ctl->yaw;
        }
        Player_AimCamera(obj, ctl, cam);
    }
    ctl->ctlModePrev = mode;
    port_mouse_seen(div, ctl->pitch);
}
