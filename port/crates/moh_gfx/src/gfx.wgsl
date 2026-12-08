// Sombreadores de gfx.rs: las primitivas de la GPU de la consola sobre la VRAM grande, y la presentación.

const TEXTURED: u32 = 0x800000u;
const RAW: u32 = 0x1000000u;
const DIRECT: u32 = 0x2000000u;

const FILTER_FAR: u32 = 1u;
const FILTER_SHARP: u32 = 2u;
const FILTER_SMOOTH: u32 = 4u;

struct DrawUni {
    size: vec2<f32>,
    /// FILTER_FAR: las texturas lejanas, con la media de los texels que cubre cada píxel. FILTER_SHARP: de cerca, cada
    /// texel sigue siendo un cuadrado pero con el borde suavizado (sin dientes ni parpadeo); FILTER_SMOOTH: de cerca,
    /// bilineal (mezcla los cuatro texels más cercanos).
    flags: u32,
    pad: u32,
    /// Píxeles de la VRAM grande por píxel de la ventana, en x y en y (en panorámico no son iguales).
    per_px: vec2<f32>,
};

@group(0) @binding(0) var<uniform> du: DrawUni;
@group(0) @binding(1) var vram: texture_2d<u32>;

struct VIn {
    @location(0) pos: vec2<f32>,
    @location(1) uv: vec2<f32>,
    @location(2) color: u32,
    @location(3) tex: u32,
    @location(4) win: u32,
    @location(5) w: f32,
    @location(6) uvbox: u32,
    @location(7) zb: f32,
    @location(8) fog: vec3<f32>,
    @location(9) fogc: u32,
};

struct VOut {
    @builtin(position) p: vec4<f32>,
    @location(0) uv: vec2<f32>,
    @location(1) color: vec3<f32>,
    @location(2) @interpolate(flat) tex: u32,
    @location(3) @interpolate(flat) win: u32,
    @location(4) @interpolate(flat) uvbox: u32,
    /// La profundidad (con corrección de perspectiva: la de verdad en cada píxel), para la niebla.
    @location(5) fz: f32,
    @location(6) @interpolate(flat) fog: vec3<f32>,
    @location(7) @interpolate(flat) fogc: u32,
};

@vertex
fn vs_draw(i: VIn) -> VOut {
    var o: VOut;
    let n = i.pos / du.size * 2.0 - 1.0;
    // Con w distinto de 1, la tarjeta interpola textura y color con corrección de perspectiva.
    // Profundidad 1/(8192·(w + zb)): más cerca, más grande, y entre 0 y 1 para todo w positivo (w, en unidades de SZ,
    // nunca baja de 1/4096). Lo que no usa el búfer la ignora.
    o.p = vec4<f32>(n.x * i.w, -n.y * i.w, i.w / (8192.0 * (i.w + i.zb)), i.w);
    o.uv = i.uv;
    o.color = vec3<f32>(f32(i.color & 0xFFu), f32((i.color >> 8u) & 0xFFu), f32((i.color >> 16u) & 0xFFu));
    o.tex = i.tex;
    o.win = i.win;
    o.uvbox = i.uvbox;
    o.fz = i.w;
    o.fog = i.fog;
    o.fogc = i.fogc;
    return o;
}

fn vram_at(x: u32, y: u32) -> u32 {
    return textureLoad(vram, vec2<u32>(x & 1023u, y & 511u), 0).r;
}

fn rgb15(t: u32) -> vec3<f32> {
    return vec3<f32>(f32(t & 31u), f32((t >> 5u) & 31u), f32((t >> 10u) & 31u));
}

fn alpha_for(tex: u32) -> f32 {
    let abr = (tex >> 28u) & 3u;
    if (abr == 0u) {
        return 0.5;
    }
    if (abr == 3u) {
        return 0.25;
    }
    return 1.0;
}

/// El texel de la textura del polígono en `uvf` (15 bits y el de semitransparencia; 0 es transparente).
fn fetch(uvf: vec2<f32>, tex: u32, win: u32, uvbox: u32) -> u32 {
    // Dentro de las coordenadas del triángulo (y su último texel): el redondeo en un borde no toma el de al lado
    // (uvbox 0: sin límite).
    let lo = vec2<f32>(f32(uvbox & 255u), f32((uvbox >> 8u) & 255u));
    let hi = vec2<f32>(f32((uvbox >> 16u) & 255u), f32(uvbox >> 24u)) + 0.999;
    var uv = max(uvf, vec2<f32>(0.0));
    if (uvbox != 0u) {
        uv = clamp(uvf, lo, hi);
    }
    var u = u32(floor(uv.x)) & 255u;
    var v = u32(floor(uv.y)) & 255u;
    let mx = win & 31u;
    let my = (win >> 5u) & 31u;
    let ox = (win >> 10u) & 31u;
    let oy = (win >> 15u) & 31u;
    u = (u & ~(mx * 8u)) | ((ox & mx) * 8u);
    v = (v & ~(my * 8u)) | ((oy & my) * 8u);
    let tpx = ((tex >> 16u) & 15u) * 64u;
    let tpy = ((tex >> 20u) & 1u) * 256u;
    let depth = (tex >> 21u) & 3u;
    let clut = tex & 0xFFFFu;
    let cx = (clut & 63u) * 16u;
    let cy = (clut >> 6u) & 511u;
    if (depth == 0u) {
        let w = vram_at(tpx + u / 4u, tpy + v);
        return vram_at(cx + ((w >> ((u & 3u) * 4u)) & 15u), cy);
    } else if (depth == 1u) {
        let w = vram_at(tpx + u / 2u, tpy + v);
        return vram_at(cx + ((w >> ((u & 1u) * 8u)) & 255u), cy);
    }
    return vram_at(tpx + u, tpy + v);
}

@fragment
fn fs_draw(i: VOut) -> @location(0) vec4<f32> {
    // Cuántos texels cubre un píxel de la ventana (antes de ramificar: las derivadas, en flujo uniforme).
    let fp = abs(dpdx(i.uv)) * du.per_px.x + abs(dpdy(i.uv)) * du.per_px.y;
    let a = alpha_for(i.tex);
    // Niebla por píxel: el color del vértice (sin niebla) hacia el del fondo, con la curva de la consola en la
    // profundidad de este píxel (lo que el GTE hacía en cada vértice).
    var col = i.color;
    if ((i.fogc & 0x1000000u) != 0u) {
        let z = max(i.fz, 0.001);
        let f = clamp(i.fog.x + i.fog.y / z + i.fog.z * z, 0.0, 1.0);
        let fc = vec3<f32>(f32(i.fogc & 0xFFu), f32((i.fogc >> 8u) & 0xFFu), f32((i.fogc >> 16u) & 0xFFu));
        col = mix(col, fc, f);
    }
    if ((i.tex & DIRECT) != 0u) {
        let t = vram_at(u32(max(i.uv.x, 0.0)), u32(max(i.uv.y, 0.0)));
        return vec4<f32>(rgb15(t) / 31.0, 1.0);
    }
    if ((i.tex & TEXTURED) == 0u) {
        return vec4<f32>(col / 255.0, a);
    }
    var t = fetch(i.uv, i.tex, i.win, i.uvbox);
    var c = rgb15(t);
    // De cerca (menos de un texel por píxel de la ventana): los cuatro texels más cercanos, cada uno con su peso
    // (bilineal; en el modo nítido, solo en una franja de un píxel en el borde entre texels). La paleta se mira en cada
    // uno, así que no se mezclan índices. Transparente si pesan más los transparentes.
    let near = max(fp.x, fp.y) < 1.0;
    if ((du.flags & (FILTER_SHARP | FILTER_SMOOTH)) != 0u && near) {
        let st = i.uv - 0.5;
        let base = floor(st);
        var f = st - base;
        if ((du.flags & FILTER_SMOOTH) == 0u) {
            f = clamp((f - 0.5) / max(fp, vec2<f32>(0.001)) + 0.5, vec2<f32>(0.0), vec2<f32>(1.0));
        }
        var acc = vec3<f32>(0.0);
        var cov = 0.0;
        var any = 0u;
        for (var k = 0; k < 4; k++) {
            let o = vec2<f32>(f32(k & 1), f32(k >> 1u));
            let wt = mix(1.0 - f.x, f.x, o.x) * mix(1.0 - f.y, f.y, o.y);
            if (wt > 0.0) {
                let s = fetch(base + o + 0.5, i.tex, i.win, i.uvbox);
                if (s != 0u) {
                    acc += rgb15(s) * wt;
                    cov += wt;
                    any = s;
                }
            }
        }
        if (cov < 0.5) {
            discard;
        }
        c = acc / cov;
        if (t == 0u) {
            t = any;
        }
    }
    // Lejos (más de un texel por píxel de la ventana), la media de los texels que cubre (hasta 4×4): la textura no parpadea al
    // moverse. Si la mayoría son transparentes, transparente; la semitransparencia, la del texel del centro.
    let k = vec2<i32>(clamp(ceil(fp - 0.01), vec2<f32>(1.0), vec2<f32>(4.0)));
    if ((du.flags & FILTER_FAR) != 0u && k.x * k.y > 1 && !near) {
        var acc = vec3<f32>(0.0);
        var n = 0;
        var any = 0u;
        for (var y = 0; y < k.y; y++) {
            for (var x = 0; x < k.x; x++) {
                let o = ((vec2<f32>(f32(x), f32(y)) + 0.5) / vec2<f32>(k) - 0.5) * fp;
                let s = fetch(i.uv + o, i.tex, i.win, i.uvbox);
                if (s != 0u) {
                    acc += rgb15(s);
                    n++;
                    any = s;
                }
            }
        }
        if (n * 2 < k.x * k.y) {
            discard;
        }
        c = acc / f32(n);
        if (t == 0u) {
            t = any;
        }
    }
    if (t == 0u) {
        discard;
    }
    let pas = (i.tex >> 26u) & 3u;
    let semi = (t & 0x8000u) != 0u;
    if ((pas == 1u && semi) || (pas == 2u && !semi)) {
        discard;
    }
    if ((i.tex & RAW) == 0u) {
        c = min(c * col / 128.0, vec3<f32>(31.0));
    }
    return vec4<f32>(c / 31.0, a);
}

// --- Presentación ---

struct DispUni {
    src: vec4<f32>,
    mode: u32,
    scale: f32,
    pad: vec2<u32>,
};

@group(0) @binding(10) var<uniform> pu: DispUni;
@group(0) @binding(11) var pvram: texture_2d<u32>;
@group(0) @binding(12) var hires: texture_2d<f32>;
@group(0) @binding(13) var samp: sampler;

struct DOut {
    @builtin(position) p: vec4<f32>,
    @location(0) uv: vec2<f32>,
};

@vertex
fn vs_disp(@builtin(vertex_index) vi: u32) -> DOut {
    var o: DOut;
    let uv = vec2<f32>(f32((vi << 1u) & 2u), f32(vi & 2u));
    o.p = vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    o.uv = uv;
    return o;
}

fn pbyte(k: u32, row: u32) -> u32 {
    let h = textureLoad(pvram, vec2<u32>((k / 2u) & 1023u, row & 511u), 0).r;
    return (h >> ((k & 1u) * 8u)) & 0xFFu;
}

@fragment
fn fs_disp(i: DOut) -> @location(0) vec4<f32> {
    // Cuántos píxeles de la VRAM grande cubre uno de la ventana (antes de ramificar: las derivadas, en flujo uniforme).
    let p0 = (pu.src.xy + i.uv * pu.src.zw) * pu.scale / vec2<f32>(textureDimensions(hires));
    let fp = fwidth(p0) * vec2<f32>(textureDimensions(hires));
    if (pu.mode == 3u) {
        return vec4<f32>(0.0, 0.0, 0.0, 1.0);
    }
    if (pu.mode == 2u) {
        // 24 bits: 3 bytes por píxel sobre las palabras de 16 de la fila.
        let x = u32(i.uv.x * pu.src.z);
        let y = u32(pu.src.y) + u32(i.uv.y * pu.src.w);
        let b = u32(pu.src.x) * 2u + x * 3u;
        return vec4<f32>(f32(pbyte(b, y)), f32(pbyte(b + 1u, y)), f32(pbyte(b + 2u, y)), 255.0) / 255.0;
    }
    if (pu.mode == 1u) {
        let x = u32(pu.src.x + i.uv.x * pu.src.z);
        let y = u32(pu.src.y + i.uv.y * pu.src.w);
        let t = textureLoad(pvram, vec2<u32>(x & 1023u, y & 511u), 0).r;
        return vec4<f32>(rgb15(t) / 31.0, 1.0);
    }
    // La zona de pantalla de la VRAM grande, sin salirse de ella al filtrar. Si es más grande que la ventana, cada píxel
    // de la ventana es la media de los de la VRAM grande que cubre (hasta 4×4 muestras): bordes suavizados.
    let size = vec2<f32>(textureDimensions(hires));
    let lo = (pu.src.xy * pu.scale + 0.5) / size;
    let hi = ((pu.src.xy + pu.src.zw) * pu.scale - 0.5) / size;
    let k = vec2<i32>(clamp(ceil(fp - 0.01), vec2<f32>(1.0), vec2<f32>(4.0)));
    var acc = vec3<f32>(0.0);
    for (var y = 0; y < k.y; y++) {
        for (var x = 0; x < k.x; x++) {
            let o = ((vec2<f32>(f32(x), f32(y)) + 0.5) / vec2<f32>(k) - 0.5) * fp / size;
            acc += textureSampleLevel(hires, samp, clamp(p0 + o, lo, hi), 0.0).rgb;
        }
    }
    return vec4<f32>(acc / f32(k.x * k.y), 1.0);
}
