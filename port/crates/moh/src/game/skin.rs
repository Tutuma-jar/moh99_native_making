//! Vértices de las mallas con esqueleto (Skin_TransformBones y Quat_ToMatrix, src/main/skin_asm.h).
//!
//! El asm hacía las cuentas con el GTE; aquí son las mismas en enteros: rotaciones en 4.12, productos con el resultado
//! entero de MAC (32 bits, sin saturar) y, donde el asm pasaba un valor por IR1..3, recortado a 16 bits como el registro.

use super::{scratchpad, Ovl};

/// MATRIX de libgte: rotación 4.12 y traslación.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Matrix {
    pub m: [[i16; 3]; 3],
    pub pad: i16,
    pub t: [i32; 3],
}

/// Bone de src/level/level.h (16 bytes en adelante).
#[repr(C)]
struct Bone {
    joint: u16,
    x: i16,
    y: i16,
    z: i16,
    _pad8: u32,
    child: *const Bone,  // 0xC
    sibling: *const Bone, // 0x10
}

// Campos de RenderObj que se leen (src/level/level.h).
const RO_SKIN_VERTS: usize = 0x80;
const RO_POSE: usize = 0x88;
const RO_JOINT_POS: usize = 0x94;
const SKIN_ZRANGE: usize = 0x3FC;

/// R · v con el resultado de MAC: `(Σ R·v) >> sf`, los 32 bits bajos.
fn mul(r: &[[i16; 3]; 3], v: [i32; 3], sf: u32) -> [i32; 3] {
    let mut o = [0; 3];
    for (i, row) in r.iter().enumerate() {
        let s: i64 = (0..3).map(|j| row[j] as i64 * v[j] as i64).sum();
        o[i] = (s >> sf) as i32;
    }
    o
}

/// Matriz de rotación del cuaternión (x, y, z, w en 4.12): la de Quat_ToMatrix, columna a columna como el asm.
pub fn quat_to_matrix(q: [i16; 4]) -> [[i16; 3]; 3] {
    let [x, y, z, w] = q.map(|c| c as i32);
    // El asm carga en el GTE R = [[x, w, z], [y, -z, w], [z, y, -x]] y la multiplica por tres vectores.
    let r: [[i16; 3]; 3] = [[x as i16, w as i16, z as i16], [y as i16, -z as i16, w as i16], [z as i16, y as i16, -x as i16]];
    let v16 = |v: i32| v as i16 as i32; // VX/VY/VZ son de 16 bits
    let c0 = mul(&r, [v16(2 * x), v16(2 * w), 0], 12);
    let c1 = mul(&r, [v16(2 * y), 0, v16(2 * w)], 12);
    let c2 = mul(&r, [0, v16(-2 * y), v16(2 * x)], 12);
    let m22 = ((w.wrapping_mul(w) >> 12) << 1) + ((z.wrapping_mul(z) >> 12) << 1) - 4096;
    [
        [(c0[0] - 4096) as i16, c1[0] as i16, c2[0] as i16],
        [c0[1] as i16, (c1[1] - 4096) as i16, c2[1] as i16],
        [c0[2] as i16, c1[2] as i16, m22 as i16],
    ]
}

/// Parte `v << 19` en una mitad alta (lo que va a IR, en unidades de 2^15) y una baja (15 bits), hacia el cero.
fn split(v: i16) -> (i32, i32) {
    let t = (v as i32).wrapping_shl(19);
    if t >= 0 {
        (t >> 15, t & 0x7FFF)
    } else {
        let n = t.wrapping_neg();
        (-(n >> 15), -(n & 0x7FFF))
    }
}

/// `v` en fijo << 19, redondeado a entero.
fn round19(v: i32) -> i32 {
    (v.wrapping_shl(1).wrapping_add(0x80000)) >> 20
}

unsafe fn transform(ovl: &Ovl, bone: *const Bone, parent: &Matrix, lists: *mut *mut u8, mdl: *mut u8) {
    let joint = (*bone).joint as i32;
    if (*ovl.skin_num_joints as u32) < joint as u32 {
        return;
    }
    let pose = *(mdl.add(RO_POSE) as *const *const [i16; 4]);
    if pose.is_null() {
        return;
    }
    let mut own = Matrix { m: quat_to_matrix(*pose.add(joint as usize)), ..Default::default() };

    // Posición: la del padre más su rotación por el desplazamiento del hueso, en fijo << 19 y en dos mitades.
    let (hx, lx) = split((*bone).x);
    let (hy, ly) = split((*bone).y);
    let (hz, lz) = split((*bone).z);
    let ir = |v: i32| v as i16 as i32;
    let hi = mul(&parent.m, [ir(hx), ir(hy), ir(hz)], 0);
    let lo = mul(&parent.m, [ir(lx), ir(ly), ir(lz)], 12);
    let pos: [i32; 3] =
        std::array::from_fn(|i| lo[i].wrapping_add(hi[i].wrapping_shl(3)).wrapping_add(parent.t[i]));
    if (*ovl.skin_num_lists as u32) < joint as u32 {
        return;
    }
    own.t = pos;

    // Los vértices del hueso: rotados con su matriz y trasladados a su posición, a g_pSkinScratch.
    let tr = pos.map(round19);
    let table = **(mdl.add(RO_SKIN_VERTS) as *const *const *const u8);
    let entry = table.add(joint as usize * 8) as *const u32;
    let verts = *entry as usize as *const [i16; 4];
    let count = *entry.add(1) as usize;
    let out = *ovl.p_skin_scratch as *mut [i16; 4];

    let zr = scratchpad().add(SKIN_ZRANGE) as *mut i32;
    *zr = (*zr).wrapping_add(count as i32);
    *lists.add(joint as usize) = out.cast();
    *ovl.p_skin_scratch = out.add(count).cast();
    for i in 0..count {
        let v = *verts.add(i);
        let r = mul(&own.m, [v[0] as i32, v[1] as i32, v[2] as i32], 0);
        let o = &mut *out.add(i);
        for k in 0..3 {
            // RTV0TR: (TR · 4096 + R · V) >> 12, de MAC1..3.
            o[k] = (((tr[k] as i64) << 12) + r[k] as i64 >> 12) as i16;
        }
    }

    if !(*bone).sibling.is_null() {
        transform(ovl, (*bone).sibling, parent, lists, mdl);
    }
    if !(*bone).child.is_null() {
        transform(ovl, (*bone).child, &own, lists, mdl);
    }
    let jp = (*(mdl.add(RO_JOINT_POS) as *const *mut [i16; 4])).add(joint as usize);
    for k in 0..3 {
        (*jp)[k] = round19(pos[k]) as i16;
    }
}

/// Recorre los huesos desde `bone` con la matriz del padre `parent` (traslación en fijo << 19): deja los vértices de
/// cada articulación girados y en su sitio en g_pSkinScratch, su puntero en `lists[joint]`, su número sumado en
/// SKIN_ZRANGE y la posición de la articulación en RenderObj.jointPos. Para (sin seguir con hermanos ni hijos) en una
/// articulación que pasa de g_SkinNumJoints o de g_SkinNumLists, o si el RenderObj no tiene pose.
#[no_mangle]
pub unsafe extern "C" fn Skin_TransformBones(bone: *const u8, parent: *const Matrix, lists: *mut *mut u8, mdl: *mut u8) -> i32 {
    transform(&super::level(), bone.cast(), &*parent, lists, mdl);
    0
}

#[no_mangle]
pub unsafe extern "C" fn Skin_TransformBones2P(bone: *const u8, parent: *const Matrix, lists: *mut *mut u8, mdl: *mut u8) -> i32 {
    transform(&super::level2p(), bone.cast(), &*parent, lists, mdl);
    0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cuaternion_identidad() {
        // w = 1 (4096 en 4.12)
        let m = quat_to_matrix([0, 0, 0, 4096]);
        assert_eq!(m, [[4096, 0, 0], [0, 4096, 0], [0, 0, 4096]]);
    }

    #[test]
    fn partir_hacia_el_cero() {
        for v in [-100i16, -1, 0, 1, 2047, -2048, 100] {
            let (h, l) = split(v);
            assert_eq!(h * 32768 + l, (v as i32) << 19);
        }
    }
}
