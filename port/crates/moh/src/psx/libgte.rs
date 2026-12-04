//! libgte: matrices, vectores y trigonometría en punto fijo (4096 = 1,0), y lo que carga y usa el GTE.
//!
//! Las funciones que en el SDK pasaban por el GTE (cargar matrices, `RotTransPers`, `MulMatrix0`…) lo hacen aquí
//! también, a través del GTE en software (gte.rs), así que dejan sus registros como el original: por ejemplo,
//! `MulMatrix0(a, b, c)` deja `a` como matriz de rotación del GTE, y hay código que cuenta con ello. Las que eran
//! cálculo puro (`RotMatrix`, `ScaleMatrix`, las raíces, `rsin`…) son cálculo en Rust.

use super::gte::{port_gte_cfc2, port_gte_cmd, port_gte_ctc2, port_gte_mfc2, port_gte_mtc2};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Matrix {
    pub m: [[i16; 3]; 3],
    pad: i16,
    pub t: [i32; 3],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Vector {
    pub v: [i32; 3],
    pad: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct SVector {
    pub v: [i16; 3],
    pad: i16,
}

// Órdenes del GTE.
const RTPS: u32 = 0x0018_0001;
/// MVMVA: RT·V0, sin traslación, con desplazamiento de 12.
const MVMVA_RT_V0: u32 = 0x0048_6012;
/// MVMVA: RT·V0 + TR, con desplazamiento de 12.
const MVMVA_RT_V0_TR: u32 = 0x0048_0012;

fn pack(a: i16, b: i16) -> u32 {
    (a as u16 as u32) | ((b as u16 as u32) << 16)
}

/// Carga una matriz en los cinco registros de control desde `base` (0: rotación, 8: luces, 16: color).
fn load_matrix(base: u32, m: &[[i16; 3]; 3]) {
    port_gte_ctc2(base, pack(m[0][0], m[0][1]));
    port_gte_ctc2(base + 1, pack(m[0][2], m[1][0]));
    port_gte_ctc2(base + 2, pack(m[1][1], m[1][2]));
    port_gte_ctc2(base + 3, pack(m[2][0], m[2][1]));
    port_gte_ctc2(base + 4, m[2][2] as u16 as u32);
}

fn load_v0(v: [i16; 3]) {
    port_gte_mtc2(0, pack(v[0], v[1]));
    port_gte_mtc2(1, v[2] as i32 as u32);
}

fn ir123() -> [i16; 3] {
    [port_gte_mfc2(9) as i16, port_gte_mfc2(10) as i16, port_gte_mfc2(11) as i16]
}

fn mac123() -> [i32; 3] {
    [port_gte_mfc2(25) as i32, port_gte_mfc2(26) as i32, port_gte_mfc2(27) as i32]
}

/// `a·b` de dos matrices 3×3 en punto fijo, pasando por el GTE: cada columna de `b`, por `a` (que queda en RT).
fn mul_gte(a: &[[i16; 3]; 3], b: &[[i16; 3]; 3]) -> [[i16; 3]; 3] {
    load_matrix(0, a);
    let mut r = [[0i16; 3]; 3];
    for c in 0..3 {
        load_v0([b[0][c], b[1][c], b[2][c]]);
        port_gte_cmd(MVMVA_RT_V0);
        let col = ir123();
        for (row, v) in col.iter().enumerate() {
            r[row][c] = *v;
        }
    }
    r
}

/// `a·b` en Rust (para RotMatrix…, que en el SDK no tocaba el GTE).
fn mul_soft(a: &[[i16; 3]; 3], b: &[[i16; 3]; 3]) -> [[i16; 3]; 3] {
    let mut r = [[0i16; 3]; 3];
    for i in 0..3 {
        for j in 0..3 {
            let s: i32 = (0..3).map(|k| a[i][k] as i32 * b[k][j] as i32).sum();
            r[i][j] = (s >> 12) as i16;
        }
    }
    r
}

// ---------------------------------------------------------------------------------------------------------------
// Trigonometría: ángulos en 4096 por vuelta.

#[no_mangle]
pub extern "C" fn rsin(a: i32) -> i32 {
    let a = (a & 0xFFF) as f64 * std::f64::consts::TAU / 4096.0;
    (a.sin() * 4096.0).round() as i32
}

#[no_mangle]
pub extern "C" fn rcos(a: i32) -> i32 {
    rsin(a + 1024)
}

/// `ratan2(y, x)`: ángulo de (x, y) en unidades de 4096 por vuelta, de -2048 a 2048.
#[no_mangle]
pub extern "C" fn ratan2(y: i32, x: i32) -> i32 {
    if x == 0 && y == 0 {
        return 0;
    }
    ((y as f64).atan2(x as f64) * 2048.0 / std::f64::consts::PI).round() as i32
}

fn isqrt(a: u64) -> u64 {
    if a == 0 {
        return 0;
    }
    let mut x = (a as f64).sqrt() as u64;
    while x * x > a {
        x -= 1;
    }
    while (x + 1) * (x + 1) <= a {
        x += 1;
    }
    x
}

#[no_mangle]
pub extern "C" fn SquareRoot0(a: i32) -> i32 {
    isqrt(a.max(0) as u64) as i32
}

/// Raíz de un número en punto fijo 20.12, en punto fijo.
#[no_mangle]
pub extern "C" fn SquareRoot12(a: i32) -> i32 {
    isqrt((a.max(0) as u64) << 12) as i32
}

// ---------------------------------------------------------------------------------------------------------------
// Matrices de rotación.

fn rot_x(a: i32) -> [[i16; 3]; 3] {
    let (s, c) = (rsin(a) as i16, rcos(a) as i16);
    [[4096, 0, 0], [0, c, -s], [0, s, c]]
}
fn rot_y(a: i32) -> [[i16; 3]; 3] {
    let (s, c) = (rsin(a) as i16, rcos(a) as i16);
    [[c, 0, s], [0, 4096, 0], [-s, 0, c]]
}
fn rot_z(a: i32) -> [[i16; 3]; 3] {
    let (s, c) = (rsin(a) as i16, rcos(a) as i16);
    [[c, -s, 0], [s, c, 0], [0, 0, 4096]]
}

/// `RotMatrix(r, m)`: la matriz de girar r.vx en X, luego r.vy en Y y luego r.vz en Z (Rz·Ry·Rx). No toca m.t.
#[no_mangle]
pub unsafe extern "C" fn RotMatrix(r: *const SVector, m: *mut Matrix) -> *mut Matrix {
    let r = &*r;
    let zy = mul_soft(&rot_z(r.v[2] as i32), &rot_y(r.v[1] as i32));
    (*m).m = mul_soft(&zy, &rot_x(r.v[0] as i32));
    m
}

/// Ry·Rx·Rz.
#[no_mangle]
pub unsafe extern "C" fn RotMatrixYXZ(r: *const SVector, m: *mut Matrix) -> *mut Matrix {
    let r = &*r;
    let yx = mul_soft(&rot_y(r.v[1] as i32), &rot_x(r.v[0] as i32));
    (*m).m = mul_soft(&yx, &rot_z(r.v[2] as i32));
    m
}

/// `RotMatrixX(a, m)`: gira m en X (m = Rx·m). Igual Y y Z.
#[no_mangle]
pub unsafe extern "C" fn RotMatrixX(a: i32, m: *mut Matrix) -> *mut Matrix {
    (*m).m = mul_soft(&rot_x(a), &(*m).m);
    m
}

#[no_mangle]
pub unsafe extern "C" fn RotMatrixY(a: i32, m: *mut Matrix) -> *mut Matrix {
    (*m).m = mul_soft(&rot_y(a), &(*m).m);
    m
}

#[no_mangle]
pub unsafe extern "C" fn RotMatrixZ(a: i32, m: *mut Matrix) -> *mut Matrix {
    (*m).m = mul_soft(&rot_z(a), &(*m).m);
    m
}

/// Escala cada columna de m por la componente de v (4096 = 1).
#[no_mangle]
pub unsafe extern "C" fn ScaleMatrix(m: *mut Matrix, v: *const Vector) -> *mut Matrix {
    let v = &*v;
    for row in (*m).m.iter_mut() {
        for (c, x) in row.iter_mut().enumerate() {
            *x = ((*x as i32 * v.v[c]) >> 12) as i16;
        }
    }
    m
}

#[no_mangle]
pub unsafe extern "C" fn TransMatrix(m: *mut Matrix, v: *const Vector) -> *mut Matrix {
    (*m).t = (*v).v;
    m
}

#[no_mangle]
pub unsafe extern "C" fn TransposeMatrix(m0: *const Matrix, m1: *mut Matrix) -> *mut Matrix {
    let a = (*m0).m;
    for i in 0..3 {
        for j in 0..3 {
            (*m1).m[i][j] = a[j][i];
        }
    }
    m1
}

/// m2 = m0·m1 (por el GTE: m0 queda como matriz de rotación).
#[no_mangle]
pub unsafe extern "C" fn MulMatrix0(m0: *const Matrix, m1: *const Matrix, m2: *mut Matrix) -> *mut Matrix {
    let r = mul_gte(&(*m0).m, &(*m1).m);
    (*m2).m = r;
    m2
}

/// m0 = m0·m1.
#[no_mangle]
pub unsafe extern "C" fn MulMatrix(m0: *mut Matrix, m1: *const Matrix) -> *mut Matrix {
    let r = mul_gte(&(*m0).m, &(*m1).m);
    (*m0).m = r;
    m0
}

/// m1 = m0·m1.
#[no_mangle]
pub unsafe extern "C" fn MulMatrix2(m0: *const Matrix, m1: *mut Matrix) -> *mut Matrix {
    let r = mul_gte(&(*m0).m, &(*m1).m);
    (*m1).m = r;
    m1
}

// ---------------------------------------------------------------------------------------------------------------
// Vectores.

/// v1 = m·v0, con vectores largos (en el SDK, partido en mitades por el GTE; aquí en 64 bits).
#[no_mangle]
pub unsafe extern "C" fn ApplyMatrixLV(m: *const Matrix, v0: *const Vector, v1: *mut Vector) -> *mut Vector {
    let (m, v) = (&(*m).m, (*v0).v);
    load_matrix(0, m);
    for i in 0..3 {
        let s: i64 = (0..3).map(|k| m[i][k] as i64 * v[k] as i64).sum();
        (*v1).v[i] = (s >> 12) as i32;
    }
    v1
}

/// v1 = m·v0 con vectores cortos (saturado a 16 bits, como IR).
#[no_mangle]
pub unsafe extern "C" fn ApplyMatrixSV(m: *const Matrix, v0: *const SVector, v1: *mut SVector) -> *mut SVector {
    load_matrix(0, &(*m).m);
    load_v0((*v0).v);
    port_gte_cmd(MVMVA_RT_V0);
    (*v1).v = ir123();
    v1
}

/// v1 = RT·v0, con la matriz de rotación que tenga el GTE.
#[no_mangle]
pub unsafe extern "C" fn ApplyRotMatrix(v0: *const SVector, v1: *mut Vector) -> *mut Vector {
    load_v0((*v0).v);
    port_gte_cmd(MVMVA_RT_V0);
    (*v1).v = mac123();
    v1
}

/// v2 = v0 × v1 (producto vectorial, en punto fijo).
#[no_mangle]
pub unsafe extern "C" fn OuterProduct12(v0: *const Vector, v1: *const Vector, v2: *mut Vector) -> *mut Vector {
    let (a, b) = ((*v0).v.map(|x| x as i64), (*v1).v.map(|x| x as i64));
    (*v2).v = [
        ((a[1] * b[2] - a[2] * b[1]) >> 12) as i32,
        ((a[2] * b[0] - a[0] * b[2]) >> 12) as i32,
        ((a[0] * b[1] - a[1] * b[0]) >> 12) as i32,
    ];
    v2
}

/// Normaliza (a longitud 4096) y devuelve la suma de los cuadrados.
fn normalize(v: [i64; 3]) -> ([i32; 3], i32) {
    let sq = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    let len = isqrt(sq as u64) as i64;
    let r = if len == 0 { [0, 0, 0] } else { v.map(|x| (x * 4096 / len) as i32) };
    (r, sq.min(i32::MAX as i64) as i32)
}

#[no_mangle]
pub unsafe extern "C" fn VectorNormal(v0: *const Vector, v1: *mut Vector) -> i32 {
    let (r, sq) = normalize((*v0).v.map(|x| x as i64));
    (*v1).v = r;
    sq
}

#[no_mangle]
pub unsafe extern "C" fn VectorNormalS(v0: *const Vector, v1: *mut SVector) -> i32 {
    let (r, sq) = normalize((*v0).v.map(|x| x as i64));
    (*v1).v = r.map(|x| x as i16);
    sq
}

#[no_mangle]
pub unsafe extern "C" fn VectorNormalSS(v0: *const SVector, v1: *mut SVector) -> i32 {
    let (r, sq) = normalize((*v0).v.map(|x| x as i64));
    (*v1).v = r.map(|x| x as i16);
    sq
}

// ---------------------------------------------------------------------------------------------------------------
// Estado del GTE.

/// Lo que dejaba InitGeom del SDK: H = 1000, profundidad para la niebla, factores de la Z media y el centro a 0.
#[no_mangle]
pub extern "C" fn InitGeom() {
    port_gte_ctc2(24, 0);
    port_gte_ctc2(25, 0);
    port_gte_ctc2(26, 1000);
    port_gte_ctc2(27, 0xEF9E);
    port_gte_ctc2(28, 0x0140_0000);
    port_gte_ctc2(29, 0x155);
    port_gte_ctc2(30, 0x100);
}

#[no_mangle]
pub extern "C" fn SetGeomOffset(x: i32, y: i32) {
    port_gte_ctc2(24, (x << 16) as u32);
    port_gte_ctc2(25, (y << 16) as u32);
}

#[no_mangle]
pub extern "C" fn SetGeomScreen(h: i32) {
    port_gte_ctc2(26, h as u32);
}

/// SetFogNear(a, h): niebla de profundidad (la de DPCT/DPCS sin IR0 propio) que empieza hacia `a` con la distancia de
/// proyección `h`: DQA = −320·a / h y DQB = 0x1400000, como la de PSY-Q.
#[no_mangle]
pub extern "C" fn SetFogNear(a: i32, h: i32) {
    if h == 0 {
        return; // en la consola, `break 7`
    }
    let dqa = (a.wrapping_mul(320)).wrapping_neg().wrapping_div(h);
    port_gte_ctc2(27, dqa as u32);
    port_gte_ctc2(28, 0x140_0000);
}

#[no_mangle]
pub unsafe extern "C" fn SetRotMatrix(m: *const Matrix) {
    load_matrix(0, &(*m).m);
}

#[no_mangle]
pub unsafe extern "C" fn SetLightMatrix(m: *const Matrix) {
    load_matrix(8, &(*m).m);
}

#[no_mangle]
pub unsafe extern "C" fn SetColorMatrix(m: *const Matrix) {
    load_matrix(16, &(*m).m);
}

#[no_mangle]
pub unsafe extern "C" fn SetTransMatrix(m: *const Matrix) {
    for i in 0..3 {
        port_gte_ctc2(5 + i as u32, (*m).t[i] as u32);
    }
}

/// Color de fondo de la luz: 0-255 a 4.8 (×16).
#[no_mangle]
pub extern "C" fn SetBackColor(r: i32, g: i32, b: i32) {
    port_gte_ctc2(13, (r << 4) as u32);
    port_gte_ctc2(14, (g << 4) as u32);
    port_gte_ctc2(15, (b << 4) as u32);
}

/// `RotTransPers(v, sxy, p, flag)`: proyecta v (rotación y traslación del GTE); deja la posición en pantalla, el
/// factor de niebla y las banderas, y devuelve SZ3 / 4.
#[no_mangle]
pub unsafe extern "C" fn RotTransPers(v: *const SVector, sxy: *mut i32, p: *mut i32, flag: *mut i32) -> i32 {
    load_v0((*v).v);
    port_gte_cmd(RTPS);
    *sxy = port_gte_mfc2(14) as i32;
    *p = port_gte_mfc2(8) as i32;
    *flag = port_gte_cfc2(31) as i32;
    (port_gte_mfc2(19) >> 2) as i32
}

/// `RotTrans(v0, v1, flag)`: v1 = RT·v0 + TR.
#[no_mangle]
pub unsafe extern "C" fn RotTrans(v0: *const SVector, v1: *mut Vector, flag: *mut i32) {
    load_v0((*v0).v);
    port_gte_cmd(MVMVA_RT_V0_TR);
    (*v1).v = mac123();
    *flag = port_gte_cfc2(31) as i32;
}

/// Como RotTrans, con el resultado saturado a 16 bits.
#[no_mangle]
pub unsafe extern "C" fn RotTransSV(v0: *const SVector, v1: *mut SVector, flag: *mut i32) {
    load_v0((*v0).v);
    port_gte_cmd(MVMVA_RT_V0_TR);
    (*v1).v = ir123();
    *flag = port_gte_cfc2(31) as i32;
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn trig() {
        assert_eq!(rsin(0), 0);
        assert_eq!(rsin(1024), 4096);
        assert_eq!(rcos(0), 4096);
        assert_eq!(rcos(2048), -4096);
        assert_eq!(ratan2(1, 0), 1024);
        assert_eq!(ratan2(0, -1), 2048);
    }

    #[test]
    fn rot_matrix_columns() {
        unsafe {
            let mut m = Matrix { m: [[0; 3]; 3], pad: 0, t: [0; 3] };
            // 90° en Z: X pasa a Y.
            RotMatrix(&SVector { v: [0, 0, 1024], pad: 0 }, &mut m);
            assert_eq!([m.m[0][0], m.m[1][0], m.m[2][0]], [0, 4096, 0]);
            // 90° en Y: X pasa a -Z.
            RotMatrix(&SVector { v: [0, 1024, 0], pad: 0 }, &mut m);
            assert_eq!([m.m[0][0], m.m[1][0], m.m[2][0]], [0, 0, -4096]);
        }
    }

    #[test]
    fn mul_by_identity() {
        unsafe {
            let id = Matrix { m: [[4096, 0, 0], [0, 4096, 0], [0, 0, 4096]], pad: 0, t: [0; 3] };
            let a = Matrix { m: [[1, 2, 3], [4, 5, 6], [7, 8, 9]], pad: 0, t: [0; 3] };
            let mut c = id;
            MulMatrix0(&a, &id, &mut c);
            assert_eq!(c.m, a.m);
        }
    }
}
