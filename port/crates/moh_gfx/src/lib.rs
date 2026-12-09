//! moh_gfx.dll: el renderizador por GPU (wgpu) del puerto nativo. Las mismas órdenes que la GPU de la consola, a más
//! resolución.
//!
//! La GPU por software de moh.exe (`psx::gpu`) sigue siendo la que manda: pinta la VRAM de 1024×512 que ve el juego (la
//! huella de las grabaciones, `StoreImage`, las texturas). Esta DLL solo mira: cada primitiva que aquella pinta se
//! pinta también aquí, en una VRAM `escala` veces más grande (`hires`), y la ventana enseña la zona de pantalla de
//! esa. Nada de lo que hace vuelve al juego, así que una partida grabada se repite igual con un renderizador que con
//! el otro. Va en una DLL para que wgpu no agrande moh.exe, que tiene que caber (con la RAM del juego) por debajo de
//! 16 MB; la interfaz, en `api.rs` y en las funciones `gfx_*` de abajo, y quien la usa, en moh/src/gfx.rs.
//!
//! - Las texturas se leen de una copia de la VRAM de la consola (`native`, 16 bits por píxel, con sus CLUT de 4 y 8
//!   bits, la ventana de textura y el bit de semitransparencia), que se pone al día con las filas que la GPU por
//!   software ha cambiado antes de cada `DrawOTag`. Así, lo que el juego pinta para usarlo luego de textura también
//!   vale, aunque a la resolución de la consola.
//! - Lo que se copia a la VRAM sin pintarlo (`LoadImage`, los vídeos, `ClearImage`, `MoveImage`) se lleva también a
//!   `hires`.
//! - La semitransparencia, con los cuatro modos de la consola como modos de mezcla; los polígonos con textura y
//!   semitransparencia se pintan en dos pasadas (los texels opacos y los semitransparentes).
#![allow(clippy::missing_safety_doc)]

mod api;

use api::{Init, Mode, Show, Vert, API_VERSION, VRAM_H, VRAM_W};
use std::ptr::addr_of_mut;

const SHADER: &str = include_str!("gfx.wgsl");

/// Un vértice tal como lo lee el sombreador.
#[repr(C)]
#[derive(Clone, Copy, bytemuck::Pod, bytemuck::Zeroable)]
struct V {
    /// Posición en píxeles de `hires`.
    pos: [f32; 2],
    /// Coordenadas de textura (texels de la página) o, con `DIRECT`, de la VRAM.
    uv: [f32; 2],
    /// 0x00BBGGRR.
    color: u32,
    /// CLUT (16 bits), página (x/64 en 16-19, y/256 en 20), profundidad (21-22) y banderas.
    tex: u32,
    /// Ventana de textura (E2): máscara x, y y desplazamiento x, y, de 5 bits cada uno.
    win: u32,
    /// Profundidad para interpolar con corrección de perspectiva (1: en línea recta, como la consola).
    w: f32,
    /// Las coordenadas de textura mínimas y máximas del triángulo (u, v, u, v; un byte cada una): con la corrección
    /// de perspectiva, un error de redondeo en el borde no puede tomar el texel de al lado.
    uvbox: u32,
    /// Lo que se suma a la profundidad (en unidades de SZ) por la entrada de la tabla de ordenación: lo que el juego
    /// pinta después gana aunque esté un poco detrás (`depth_slack` por entrada de diferencia). Así se respetan los
    /// polígonos que se tapan a propósito por el orden (molduras, marcas de bala, sangre, chispas) y solo se corrigen
    /// los que se cruzan de verdad.
    zb: f32,
    /// Niebla por píxel (`api::Mode::fog`).
    fog: [f32; 3],
    fogc: u32,
    /// Luz puntual (`api::Mode::light`) y la posición del vértice en el espacio de la cámara.
    light: [f32; 4],
    lc: [f32; 3],
}

const TEXTURED: u32 = 1 << 23;
const RAW: u32 = 1 << 24;
const DIRECT: u32 = 1 << 25;
/// Pasada: 0 todos los texels, 1 solo los opacos, 2 solo los semitransparentes.
const PASS_SHIFT: u32 = 26;
/// Modo de semitransparencia (para el alfa que usan los modos 0 y 3).
const ABR_SHIFT: u32 = 28;

/// Qué tubería: opaca o uno de los cuatro modos de semitransparencia (de 0 a 4), más `PIPES_PER_Z` por el uso del búfer
/// de profundidad: sin él (solo el orden de la tabla), mirándolo y escribiéndolo, o solo mirándolo (semitransparente).
const PIPE_OPAQUE: usize = 0;
const PIPES_PER_Z: usize = 5;
const Z_OFF: usize = 0;
const Z_WRITE: usize = 1;
const Z_TEST: usize = 2;
/// Formato del búfer de profundidad: 1/w (más cerca, más grande; se borra a 0).
const DEPTH: wgpu::TextureFormat = wgpu::TextureFormat::Depth32Float;
/// Lo que pueden adelantarse (en entradas de la tabla) los triángulos cuyos vértices difieren en profundidad como mucho
/// `SMALL_SPAN` unidades de SZ.
const REACH_SMALL: f32 = 12.0;
const SMALL_SPAN: f32 = 64.0;

struct Batch {
    pipe: usize,
    scissor: [u32; 4],
    start: u32,
    count: u32,
}

#[repr(C)]
#[derive(Clone, Copy, bytemuck::Pod, bytemuck::Zeroable)]
struct DrawUni {
    size: [f32; 2],
    /// 1: las texturas lejanas, filtradas; 2, de cerca, con el borde de cada texel suavizado; 4, de cerca, bilineales
    /// (`MOH_TEXFILTER`: 0, como en la consola; 1, lejos y nítido, lo de siempre; 2, lejos y suave).
    flags: u32,
    pad: u32,
    /// Píxeles de `hires` por píxel de la ventana (lo que se reduce al presentar), en x y en y, para filtrar las
    /// texturas según lo que se ve.
    per_px: [f32; 2],
}

#[repr(C)]
#[derive(Clone, Copy, bytemuck::Pod, bytemuck::Zeroable)]
struct DispUni {
    /// Zona de la fuente (en píxeles de la consola): x, y, ancho, alto.
    src: [f32; 4],
    /// 0: `hires`; 1: VRAM de la consola a 15 bits; 2: a 24 bits; 3: nada (negro).
    mode: u32,
    scale: f32,
    _pad: [u32; 2],
}

struct Gfx {
    surface: wgpu::Surface<'static>,
    device: wgpu::Device,
    queue: wgpu::Queue,
    config: wgpu::SurfaceConfiguration,
    scale: u32,
    native: wgpu::Texture,
    hires: wgpu::Texture,
    scratch: wgpu::Texture,
    hires_view: wgpu::TextureView,
    depth_view: wgpu::TextureView,
    /// Borrar el búfer de profundidad en la próxima pasada (al empezar cada tabla de ordenación).
    clear_depth: bool,
    /// Unidades de SZ por entrada de la tabla (`MOH_DEPTH_SLACK`; una entrada son 16).
    depth_slack: f32,
    /// Cuántas entradas puede apartarse la de un vértice de la que le toca por su profundidad (`MOH_DEPTH_REACH`;
    /// negativo: sin tope).
    depth_reach: f32,
    pipes: Vec<wgpu::RenderPipeline>,
    draw_bg: wgpu::BindGroup,
    disp_pipe: wgpu::RenderPipeline,
    disp_bg: wgpu::BindGroup,
    disp_uni: wgpu::Buffer,
    draw_uni: wgpu::Buffer,
    draw_flags: u32,
    per_px: [f32; 2],
    vbuf: wgpu::Buffer,
    verts: Vec<V>,
    batches: Vec<Batch>,
    /// La VRAM de la consola y sus filas cambiadas, en moh.exe.
    vram: *const u16,
    dirty: *mut u64,
}

static mut GFX: Option<Gfx> = None;
static mut LOG: Option<extern "C" fn(*const u8, usize)> = None;

fn gfx() -> Option<&'static mut Gfx> {
    unsafe { (*addr_of_mut!(GFX)).as_mut() }
}

fn log(s: &str) {
    if let Some(f) = unsafe { LOG } {
        f(s.as_ptr(), s.len());
    }
}

macro_rules! log {
    ($($t:tt)*) => { log(&format!($($t)*)) };
}

/// Vale para una ventana de Win32 de la que solo se tiene el HWND.
struct Win32(isize, isize);

impl raw_window_handle::HasWindowHandle for Win32 {
    fn window_handle(&self) -> Result<raw_window_handle::WindowHandle<'_>, raw_window_handle::HandleError> {
        let hwnd = std::num::NonZeroIsize::new(self.0).ok_or(raw_window_handle::HandleError::Unavailable)?;
        let mut h = raw_window_handle::Win32WindowHandle::new(hwnd);
        h.hinstance = std::num::NonZeroIsize::new(self.1);
        Ok(unsafe { raw_window_handle::WindowHandle::borrow_raw(h.into()) })
    }
}

/// Abre el renderizador sobre la ventana. Devuelve la escala que ha podido poner, o 0 si no hay GPU que valga (moh.exe
/// sigue entonces con la ventana por software).
#[no_mangle]
pub unsafe extern "C" fn gfx_init(init: *const Init) -> u32 {
    let init = &*init;
    LOG = Some(init.log);
    if init.version != API_VERSION {
        log!("gfx: la DLL es de otra versión ({API_VERSION}, moh.exe pide {})", init.version);
        return 0;
    }
    match Gfx::new(init) {
        Ok(g) => {
            let s = g.scale;
            *addr_of_mut!(GFX) = Some(g);
            s
        }
        Err(e) => {
            log!("gfx: sin renderizador por GPU ({e})");
            0
        }
    }
}

fn blend(op: wgpu::BlendOperation, src: wgpu::BlendFactor, dst: wgpu::BlendFactor) -> Option<wgpu::BlendState> {
    Some(wgpu::BlendState {
        color: wgpu::BlendComponent { src_factor: src, dst_factor: dst, operation: op },
        alpha: wgpu::BlendComponent::REPLACE,
    })
}

impl Gfx {
    fn new(init: &Init) -> Result<Gfx, String> {
        let instance = wgpu::Instance::new(wgpu::InstanceDescriptor::new_without_display_handle());
        let display = raw_window_handle::RawDisplayHandle::Windows(raw_window_handle::WindowsDisplayHandle::new());
        let window = Win32(init.hwnd, init.hinstance);
        let target = wgpu::SurfaceTargetUnsafe::RawHandle {
            raw_display_handle: Some(display),
            raw_window_handle: raw_window_handle::HasWindowHandle::window_handle(&window)
                .map_err(|e| e.to_string())?
                .as_raw(),
        };
        let surface = unsafe { instance.create_surface_unsafe(target) }.map_err(|e| e.to_string())?;
        let adapter = pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
            power_preference: wgpu::PowerPreference::HighPerformance,
            force_fallback_adapter: false,
            compatible_surface: Some(&surface),
            apply_limit_buckets: false,
        }))
        .map_err(|e| e.to_string())?;
        let ainfo = adapter.get_info();
        let limits = adapter.limits();
        let max = limits.max_texture_dimension_2d;
        let scale = init.scale.clamp(1, 8).min(max / VRAM_W as u32).max(1);
        let (device, queue) = pollster::block_on(adapter.request_device(&wgpu::DeviceDescriptor {
            label: Some("moh"),
            required_limits: wgpu::Limits { max_texture_dimension_2d: max, ..wgpu::Limits::downlevel_defaults() },
            ..Default::default()
        }))
        .map_err(|e| e.to_string())?;
        log!("gfx: {} ({:?}), escala {scale} ({}×{})", ainfo.name, ainfo.backend, VRAM_W as u32 * scale, VRAM_H as u32 * scale);
        // Los errores de validación, al registro (por defecto wgpu se para con un pánico).
        device.on_uncaptured_error(std::sync::Arc::new(|e: wgpu::Error| log!("gfx: error de wgpu: {e}")));

        let caps = surface.get_capabilities(&adapter);
        let format = caps
            .formats
            .iter()
            .copied()
            .find(|f| f.remove_srgb_suffix() == *f)
            .or(caps.formats.first().copied())
            .ok_or("la superficie no tiene formatos")?;
        let present_mode = [wgpu::PresentMode::Mailbox, wgpu::PresentMode::Immediate]
            .into_iter()
            .find(|m| caps.present_modes.contains(m))
            .unwrap_or(wgpu::PresentMode::Fifo);
        let config = wgpu::SurfaceConfiguration {
            usage: wgpu::TextureUsages::RENDER_ATTACHMENT,
            format,
            color_space: Default::default(),
            width: 960,
            height: 720,
            present_mode,
            desired_maximum_frame_latency: 1,
            alpha_mode: caps.alpha_modes[0],
            view_formats: vec![],
        };
        surface.configure(&device, &config);

        let tex = |label, w, h, format, usage| {
            device.create_texture(&wgpu::TextureDescriptor {
                label: Some(label),
                size: wgpu::Extent3d { width: w, height: h, depth_or_array_layers: 1 },
                mip_level_count: 1,
                sample_count: 1,
                dimension: wgpu::TextureDimension::D2,
                format,
                usage,
                view_formats: &[],
                texture_binding_view_dimension: None,
            })
        };
        use wgpu::TextureUsages as U;
        let native =
            tex("native", VRAM_W as u32, VRAM_H as u32, wgpu::TextureFormat::R16Uint, U::TEXTURE_BINDING | U::COPY_DST);
        let (hw, hh) = (VRAM_W as u32 * scale, VRAM_H as u32 * scale);
        // 10 bits por canal (la consola tenía 5): sin escalones al mezclar humo sobre humo ni en los cielos oscuros.
        let rgba = wgpu::TextureFormat::Rgb10a2Unorm;
        let hires = tex("hires", hw, hh, rgba, U::RENDER_ATTACHMENT | U::TEXTURE_BINDING | U::COPY_SRC | U::COPY_DST);
        let scratch = tex("scratch", hw, hh, rgba, U::COPY_SRC | U::COPY_DST);
        let depth = tex("depth", hw, hh, DEPTH, U::RENDER_ATTACHMENT);
        let depth_view = depth.create_view(&Default::default());
        let native_view = native.create_view(&Default::default());
        let hires_view = hires.create_view(&Default::default());

        let shader = device.create_shader_module(wgpu::ShaderModuleDescriptor {
            label: Some("gfx.wgsl"),
            source: wgpu::ShaderSource::Wgsl(SHADER.into()),
        });
        let info = pollster::block_on(shader.get_compilation_info());
        let errors: Vec<String> = info
            .messages
            .iter()
            .filter(|m| m.message_type == wgpu::CompilationMessageType::Error)
            .map(|m| format!("{} ({:?})", m.message, m.location))
            .collect();
        if !errors.is_empty() {
            return Err(format!("gfx.wgsl: {}", errors.join("; ")));
        }

        // Dibujo: el tamaño de `hires` y la VRAM de la consola.
        let draw_uni = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("draw_uni"),
            size: std::mem::size_of::<DrawUni>() as u64,
            usage: wgpu::BufferUsages::UNIFORM | wgpu::BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let flags = match std::env::var("MOH_TEXFILTER").as_deref().map(str::trim) {
            Ok("0") => 0,
            Ok("2") => 1 | 4,
            _ => 1 | 2,
        };
        queue.write_buffer(&draw_uni, 0, bytemuck::bytes_of(&DrawUni {
                size: [hw as f32, hh as f32],
                flags,
                pad: 0,
                per_px: [1.0, 1.0],
            }));
        let uni_entry = |binding, visibility| wgpu::BindGroupLayoutEntry {
            binding,
            visibility,
            ty: wgpu::BindingType::Buffer {
                ty: wgpu::BufferBindingType::Uniform,
                has_dynamic_offset: false,
                min_binding_size: None,
            },
            count: None,
        };
        let tex_entry = |binding, sample_type| wgpu::BindGroupLayoutEntry {
            binding,
            visibility: wgpu::ShaderStages::FRAGMENT,
            ty: wgpu::BindingType::Texture {
                sample_type,
                view_dimension: wgpu::TextureViewDimension::D2,
                multisampled: false,
            },
            count: None,
        };
        let draw_bgl = device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor {
            label: Some("draw"),
            entries: &[
                uni_entry(0, wgpu::ShaderStages::VERTEX_FRAGMENT),
                tex_entry(1, wgpu::TextureSampleType::Uint),
            ],
        });
        let draw_bg = device.create_bind_group(&wgpu::BindGroupDescriptor {
            label: Some("draw"),
            layout: &draw_bgl,
            entries: &[
                wgpu::BindGroupEntry { binding: 0, resource: draw_uni.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 1, resource: wgpu::BindingResource::TextureView(&native_view) },
            ],
        });
        let draw_layout = device.create_pipeline_layout(&wgpu::PipelineLayoutDescriptor {
            label: Some("draw"),
            bind_group_layouts: &[Some(&draw_bgl)],
            immediate_size: 0,
        });
        let attrs = wgpu::vertex_attr_array![0 => Float32x2, 1 => Float32x2, 2 => Uint32, 3 => Uint32, 4 => Uint32, 5 => Float32, 6 => Uint32, 7 => Float32, 8 => Float32x3, 9 => Uint32, 10 => Float32x4, 11 => Float32x3];
        use wgpu::{BlendFactor as F, BlendOperation as O};
        let blends = [
            None,
            blend(O::Add, F::SrcAlpha, F::OneMinusSrcAlpha), // 0: B/2 + F/2
            blend(O::Add, F::One, F::One),                   // 1: B + F
            blend(O::ReverseSubtract, F::One, F::One),       // 2: B - F
            blend(O::Add, F::SrcAlpha, F::One),              // 3: B + F/4
        ];
        let zstates = [
            (false, wgpu::CompareFunction::Always),
            (true, wgpu::CompareFunction::GreaterEqual),
            (false, wgpu::CompareFunction::GreaterEqual),
        ];
        let pipes = zstates
            .iter()
            .flat_map(|z| blends.iter().map(move |b| (*z, b)))
            .map(|((zw, zc), b)| {
                device.create_render_pipeline(&wgpu::RenderPipelineDescriptor {
                    label: Some("draw"),
                    layout: Some(&draw_layout),
                    vertex: wgpu::VertexState {
                        module: &shader,
                        entry_point: Some("vs_draw"),
                        compilation_options: Default::default(),
                        buffers: &[Some(wgpu::VertexBufferLayout {
                            array_stride: std::mem::size_of::<V>() as u64,
                            step_mode: wgpu::VertexStepMode::Vertex,
                            attributes: &attrs,
                        })],
                    },
                    primitive: wgpu::PrimitiveState::default(),
                    depth_stencil: Some(wgpu::DepthStencilState {
                        format: DEPTH,
                        depth_write_enabled: Some(zw),
                        depth_compare: Some(zc),
                        stencil: Default::default(),
                        bias: Default::default(),
                    }),
                    multisample: Default::default(),
                    fragment: Some(wgpu::FragmentState {
                        module: &shader,
                        entry_point: Some("fs_draw"),
                        compilation_options: Default::default(),
                        targets: &[Some(wgpu::ColorTargetState {
                            format: rgba,
                            blend: *b,
                            write_mask: wgpu::ColorWrites::ALL,
                        })],
                    }),
                    multiview_mask: None,
                    cache: None,
                })
            })
            .collect();

        // Presentación: la zona de pantalla de `hires` (o de la VRAM de la consola) en la ventana.
        let disp_uni = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("disp_uni"),
            size: std::mem::size_of::<DispUni>() as u64,
            usage: wgpu::BufferUsages::UNIFORM | wgpu::BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let sampler = device.create_sampler(&wgpu::SamplerDescriptor {
            mag_filter: wgpu::FilterMode::Linear,
            min_filter: wgpu::FilterMode::Linear,
            ..Default::default()
        });
        let disp_bgl = device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor {
            label: Some("disp"),
            entries: &[
                uni_entry(10, wgpu::ShaderStages::FRAGMENT),
                tex_entry(11, wgpu::TextureSampleType::Uint),
                tex_entry(12, wgpu::TextureSampleType::Float { filterable: true }),
                wgpu::BindGroupLayoutEntry {
                    binding: 13,
                    visibility: wgpu::ShaderStages::FRAGMENT,
                    ty: wgpu::BindingType::Sampler(wgpu::SamplerBindingType::Filtering),
                    count: None,
                },
            ],
        });
        let disp_bg = device.create_bind_group(&wgpu::BindGroupDescriptor {
            label: Some("disp"),
            layout: &disp_bgl,
            entries: &[
                wgpu::BindGroupEntry { binding: 10, resource: disp_uni.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 11, resource: wgpu::BindingResource::TextureView(&native_view) },
                wgpu::BindGroupEntry { binding: 12, resource: wgpu::BindingResource::TextureView(&hires_view) },
                wgpu::BindGroupEntry { binding: 13, resource: wgpu::BindingResource::Sampler(&sampler) },
            ],
        });
        let disp_layout = device.create_pipeline_layout(&wgpu::PipelineLayoutDescriptor {
            label: Some("disp"),
            bind_group_layouts: &[Some(&disp_bgl)],
            immediate_size: 0,
        });
        let disp_pipe = device.create_render_pipeline(&wgpu::RenderPipelineDescriptor {
            label: Some("disp"),
            layout: Some(&disp_layout),
            vertex: wgpu::VertexState {
                module: &shader,
                entry_point: Some("vs_disp"),
                compilation_options: Default::default(),
                buffers: &[],
            },
            primitive: wgpu::PrimitiveState::default(),
            depth_stencil: None,
            multisample: Default::default(),
            fragment: Some(wgpu::FragmentState {
                module: &shader,
                entry_point: Some("fs_disp"),
                compilation_options: Default::default(),
                targets: &[Some(wgpu::ColorTargetState { format, blend: None, write_mask: wgpu::ColorWrites::ALL })],
            }),
            multiview_mask: None,
            cache: None,
        });

        let vbuf = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("verts"),
            size: 1 << 20,
            usage: wgpu::BufferUsages::VERTEX | wgpu::BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        // Toda la VRAM, a subir la primera vez.
        unsafe { std::slice::from_raw_parts_mut(init.dirty, VRAM_H / 64).fill(!0) };
        Ok(Gfx {
            surface,
            device,
            queue,
            config,
            scale,
            native,
            hires,
            scratch,
            hires_view,
            depth_view,
            clear_depth: true,
            depth_slack: std::env::var("MOH_DEPTH_SLACK").ok().and_then(|v| v.parse().ok()).unwrap_or(8.0),
            depth_reach: std::env::var("MOH_DEPTH_REACH").ok().and_then(|v| v.parse().ok()).unwrap_or(2.0),
            pipes,
            draw_bg,
            disp_pipe,
            disp_bg,
            disp_uni,
            draw_uni,
            draw_flags: flags,
            per_px: [1.0, 1.0],
            vbuf,
            verts: Vec::new(),
            batches: Vec::new(),
            vram: init.vram,
            dirty: init.dirty,
        })
    }

    /// Manda a la GPU las primitivas pendientes.
    fn flush(&mut self) {
        if self.batches.is_empty() {
            return;
        }
        let bytes: &[u8] = bytemuck::cast_slice(&self.verts);
        if bytes.len() as u64 > self.vbuf.size() {
            self.vbuf = self.device.create_buffer(&wgpu::BufferDescriptor {
                label: Some("verts"),
                size: (bytes.len() as u64).next_power_of_two(),
                usage: wgpu::BufferUsages::VERTEX | wgpu::BufferUsages::COPY_DST,
                mapped_at_creation: false,
            });
        }
        self.queue.write_buffer(&self.vbuf, 0, bytes);
        let mut enc = self.device.create_command_encoder(&Default::default());
        {
            let mut pass = enc.begin_render_pass(&wgpu::RenderPassDescriptor {
                label: Some("draw"),
                color_attachments: &[Some(wgpu::RenderPassColorAttachment {
                    view: &self.hires_view,
                    depth_slice: None,
                    resolve_target: None,
                    ops: wgpu::Operations { load: wgpu::LoadOp::Load, store: wgpu::StoreOp::Store },
                })],
                depth_stencil_attachment: Some(wgpu::RenderPassDepthStencilAttachment {
                    view: &self.depth_view,
                    depth_ops: Some(wgpu::Operations {
                        load: if self.clear_depth { wgpu::LoadOp::Clear(0.0) } else { wgpu::LoadOp::Load },
                        store: wgpu::StoreOp::Store,
                    }),
                    stencil_ops: None,
                }),
                timestamp_writes: None,
                occlusion_query_set: None,
                multiview_mask: None,
            });
            self.clear_depth = false;
            pass.set_bind_group(0, &self.draw_bg, &[]);
            pass.set_vertex_buffer(0, self.vbuf.slice(..));
            let mut cur = usize::MAX;
            for b in &self.batches {
                if b.pipe != cur {
                    pass.set_pipeline(&self.pipes[b.pipe]);
                    cur = b.pipe;
                }
                pass.set_scissor_rect(b.scissor[0], b.scissor[1], b.scissor[2], b.scissor[3]);
                pass.draw(b.start..b.start + b.count, 0..1);
            }
        }
        self.queue.submit([enc.finish()]);
        self.verts.clear();
        self.batches.clear();
    }

    /// Sube a `native` las filas que la GPU por software ha cambiado.
    fn sync_native(&mut self) {
        self.flush();
        let d = unsafe { std::slice::from_raw_parts_mut(self.dirty, VRAM_H / 64) };
        let vram = unsafe { std::slice::from_raw_parts(self.vram, VRAM_W * VRAM_H) };
        let dirty = |y: usize| d[y / 64] & (1 << (y % 64)) != 0;
        let mut y = 0;
        while y < VRAM_H {
            if !dirty(y) {
                y += 1;
                continue;
            }
            let y0 = y;
            while y < VRAM_H && dirty(y) {
                y += 1;
            }
            let rows = &vram[y0 * VRAM_W..y * VRAM_W];
            self.queue.write_texture(
                wgpu::TexelCopyTextureInfo {
                    texture: &self.native,
                    mip_level: 0,
                    origin: wgpu::Origin3d { x: 0, y: y0 as u32, z: 0 },
                    aspect: wgpu::TextureAspect::All,
                },
                bytemuck::cast_slice(rows),
                wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(VRAM_W as u32 * 2), rows_per_image: None },
                wgpu::Extent3d { width: VRAM_W as u32, height: (y - y0) as u32, depth_or_array_layers: 1 },
            );
        }
        d.fill(0);
    }

    fn scissor(&self, x1: i32, y1: i32, x2: i32, y2: i32) -> Option<[u32; 4]> {
        let s = self.scale as i32;
        let (x1, y1) = (x1.clamp(0, VRAM_W as i32 - 1), y1.clamp(0, VRAM_H as i32 - 1));
        let (x2, y2) = (x2.min(VRAM_W as i32 - 1), y2.min(VRAM_H as i32 - 1));
        if x2 < x1 || y2 < y1 {
            return None;
        }
        Some([(x1 * s) as u32, (y1 * s) as u32, ((x2 - x1 + 1) * s) as u32, ((y2 - y1 + 1) * s) as u32])
    }

    fn push(&mut self, pipe: usize, scissor: [u32; 4], vs: &[V]) {
        let start = self.verts.len() as u32;
        self.verts.extend_from_slice(vs);
        if let Some(b) = self.batches.last_mut() {
            if b.pipe == pipe && b.scissor == scissor && b.start + b.count == start {
                b.count += vs.len() as u32;
                return;
            }
        }
        self.batches.push(Batch { pipe, scissor, start, count: vs.len() as u32 });
    }

    /// Triángulos (de tres en tres vértices) con el modo dado.
    fn tris(&mut self, m: &Mode, vs: &[Vert]) {
        self.tris_box(m, vs, false);
    }

    /// `tris`; `rect`: de un rectángulo de la consola, que no pinta su última columna ni su última fila de texels (las
    /// coordenadas de textura de sus esquinas de la derecha y de abajo ya son las del texel de al lado).
    fn tris_box(&mut self, m: &Mode, vs: &[Vert], rect: bool) {
        let Some(sc) = self.scissor(m.area[0], m.area[1], m.area[2], m.area[3]) else { return };
        let s = self.scale as f32;
        let textured = m.textured != 0;
        // Panorámico: lo 2D, a 3/4 del ancho alrededor del centro del área de dibujo (la ventana lo estira 4/3), salvo
        // lo que va de borde a borde y es un relleno liso o semitransparente (destellos, y los fundidos, que son de un
        // trozo de textura: ScreenFade_Create, src/level/fade.c), que tiene que seguir cubriéndolo todo.
        let squeezed;
        let vs = if m.hud != 0 && !vs.is_empty() {
            let (lo, hi) = vs.iter().fold((f32::MAX, f32::MIN), |(lo, hi), v| (lo.min(v.x), hi.max(v.x)));
            let full = (!textured || m.semi >= 0) && lo <= m.area[0] as f32 && hi >= m.area[2] as f32;
            if full {
                vs
            } else {
                let cx = (m.area[0] + m.area[2] + 1) as f32 / 2.0;
                squeezed = vs.iter().map(|v| Vert { x: cx + (v.x - cx) * 0.75, ..*v }).collect::<Vec<_>>();
                &squeezed[..]
            }
        } else {
            vs
        };
        let mut tex = 0;
        if textured {
            tex = (m.clut & 0xFFFF)
                | (((m.tpx as u32 / 64) & 15) << 16)
                | (((m.tpy as u32 / 256) & 1) << 20)
                | ((m.depth & 3) << 21)
                | TEXTURED
                | if m.raw != 0 { RAW } else { 0 };
        }
        // 0: sin límite (un rectángulo que pasa del texel 255 y da la vuelta en la página).
        let uvbox = |t: &[Vert]| {
            if t.iter().any(|p| p.u > 255.0 || p.v > 255.0) {
                return 0;
            }
            let b = |f: fn(&Vert) -> f32, max: bool| {
                let it = t.iter().map(|p| f(p).clamp(0.0, 255.0) as u32);
                if max { it.max() } else { it.min() }.unwrap_or(0)
            };
            let (u0, v0, mut u1, mut v1) = (b(|p| p.u, false), b(|p| p.v, false), b(|p| p.u, true), b(|p| p.v, true));
            if rect {
                u1 = u1.saturating_sub(1).max(u0);
                v1 = v1.saturating_sub(1).max(v0);
            }
            u0 | v0 << 8 | u1 << 16 | v1 << 24
        };
        // La entrada de la tabla, como mucho `depth_reach` entradas (de 16 unidades de SZ) más cerca o más lejos de la
        // que le tocaría a cada vértice por su profundidad: el orden del juego desempata lo que está casi a la par
        // (molduras, marcas de bala), pero una pared recortada junto a la cámara (entrada 2) que se alarga hasta el
        // fondo no tapa lo que tiene claramente delante (la manivela de la misión 5).
        // Los triángulos casi a la misma profundidad en sus tres vértices (restos, chispas, sprites: el juego los adelanta
        // a propósito hasta 10 entradas para que queden encima de donde caen) pueden ir hasta `REACH_SMALL` entradas más
        // cerca; las paredes largas, no.
        let (slack, reach) = (self.depth_slack, self.depth_reach);
        let zb_at = |w: f32, fwd: f32| {
            if m.zbuf < 0 {
                0.0
            } else if w > 1.0 && reach >= 0.0 {
                (m.zbuf as f32).clamp(w / 16.0 - fwd, w / 16.0 + reach) * slack
            } else {
                m.zbuf as f32 * slack
            }
        };
        let fwd_of = |t: &[Vert]| {
            let (lo, hi) = t.iter().fold((f32::MAX, f32::MIN), |(lo, hi), p| (lo.min(p.w), hi.max(p.w)));
            if hi - lo <= SMALL_SPAN { reach.max(REACH_SMALL) } else { reach }
        };
        let (zw, zt) = if m.zbuf >= 0 { (Z_WRITE * PIPES_PER_Z, Z_TEST * PIPES_PER_Z) } else { (Z_OFF, Z_OFF) };
        let mk = |p: &Vert, flags: u32, uvbox: u32, fwd: f32| V {
            pos: [p.x * s, p.y * s],
            uv: [p.u, p.v],
            color: p.color,
            tex: tex | flags,
            win: m.win,
            w: p.w,
            uvbox,
            zb: zb_at(p.w, fwd),
            fog: m.fog,
            fogc: m.fog_color,
            light: m.light,
            lc: p.c,
        };
        let build = |flags: u32| {
            vs.chunks(3).flat_map(|t| {
                let (bx, fwd) = (uvbox(t), fwd_of(t));
                t.iter().map(move |p| mk(p, flags, bx, fwd))
            })
            .collect::<Vec<_>>()
        };
        if m.semi < 0 {
            self.push(zw + PIPE_OPAQUE, sc, &build(0));
            return;
        }
        let abr = (m.semi & 3) as u32;
        if !textured {
            self.push(zt + 1 + abr as usize, sc, &build(abr << ABR_SHIFT));
        } else {
            // Los texels con el bit 15 a 0 son opacos aunque la primitiva sea semitransparente.
            self.push(zw + PIPE_OPAQUE, sc, &build(1 << PASS_SHIFT));
            self.push(zt + 1 + abr as usize, sc, &build((2 << PASS_SHIFT) | (abr << ABR_SHIFT)));
        }
    }

    /// Un rectángulo de la consola (x, y, ancho, alto, en sus píxeles) como dos triángulos.
    #[allow(clippy::too_many_arguments)]
    fn quad(&mut self, m: &Mode, x: f32, y: f32, w: f32, h: f32, color: u32, uv: (f32, f32)) {
        let p = |dx: f32, dy: f32| Vert { x: x + dx, y: y + dy, color, u: uv.0 + dx, v: uv.1 + dy, w: 1.0, c: [0.0; 3] };
        let (a, b, c, d) = (p(0.0, 0.0), p(w, 0.0), p(0.0, h), p(w, h));
        self.tris_box(m, &[a, b, c, b, c, d], true);
    }

    /// Copia la zona dada de `native` a `hires` (lo que se ha subido a la VRAM sin pintarlo).
    fn blit(&mut self, x: i32, y: i32, w: i32, h: i32) {
        self.sync_native();
        let Some(sc) = self.scissor(0, 0, VRAM_W as i32 - 1, VRAM_H as i32 - 1) else { return };
        let s = self.scale as f32;
        let p = |dx: i32, dy: i32| V {
            pos: [(x + dx) as f32 * s, (y + dy) as f32 * s],
            uv: [(x + dx) as f32, (y + dy) as f32],
            color: 0,
            tex: DIRECT,
            win: 0,
            w: 1.0,
            uvbox: 0,
            zb: 0.0,
            fog: [0.0; 3],
            fogc: 0,
            light: [0.0; 4],
            lc: [0.0; 3],
        };
        let (a, b, c, d) = (p(0, 0), p(w, 0), p(0, h), p(w, h));
        self.push(PIPE_OPAQUE, sc, &[a, b, c, b, c, d]);
    }

    /// `MoveImage`: copia una zona de la VRAM a otra.
    fn copy(&mut self, sx: i32, sy: i32, w: i32, h: i32, dx: i32, dy: i32) {
        self.flush();
        let s = self.scale;
        let fits = |x: i32, y: i32| x >= 0 && y >= 0 && x + w <= VRAM_W as i32 && y + h <= VRAM_H as i32;
        if w <= 0 || h <= 0 || !fits(sx, sy) || !fits(dx, dy) {
            // Las copias que dan la vuelta a la VRAM: desde la de la consola.
            self.blit(dx.max(0), dy.max(0), w.min(VRAM_W as i32), h.min(VRAM_H as i32));
            return;
        }
        fn at(t: &wgpu::Texture, s: u32, x: i32, y: i32) -> wgpu::TexelCopyTextureInfo<'_> {
            wgpu::TexelCopyTextureInfo {
                texture: t,
                mip_level: 0,
                origin: wgpu::Origin3d { x: x as u32 * s, y: y as u32 * s, z: 0 },
                aspect: wgpu::TextureAspect::All,
            }
        }
        let size = wgpu::Extent3d { width: w as u32 * s, height: h as u32 * s, depth_or_array_layers: 1 };
        let mut enc = self.device.create_command_encoder(&Default::default());
        enc.copy_texture_to_texture(at(&self.hires, s, sx, sy), at(&self.scratch, s, sx, sy), size);
        enc.copy_texture_to_texture(at(&self.scratch, s, sx, sy), at(&self.hires, s, dx, dy), size);
        self.queue.submit([enc.finish()]);
    }

    fn present(&mut self, sh: &Show, width: u32, height: u32) {
        self.sync_native();
        let (width, height) = (width.max(1), height.max(1));
        if self.config.width != width || self.config.height != height {
            self.config.width = width;
            self.config.height = height;
            self.surface.configure(&self.device, &self.config);
        }
        let frame = match self.surface.get_current_texture() {
            wgpu::CurrentSurfaceTexture::Success(f) => f,
            wgpu::CurrentSurfaceTexture::Suboptimal(f) => f,
            wgpu::CurrentSurfaceTexture::Outdated | wgpu::CurrentSurfaceTexture::Lost => {
                self.surface.configure(&self.device, &self.config);
                return;
            }
            _ => return,
        };
        let (src, mode) = if sh.vram != 0 {
            ([0.0, 0.0, VRAM_W as f32, VRAM_H as f32], 0)
        } else if sh.enabled == 0 {
            ([0.0; 4], 3)
        } else {
            ([sh.x as f32, sh.y as f32, sh.w as f32, sh.h as f32], if sh.rgb24 != 0 { 2 } else { 0 })
        };
        let u = DispUni { src, mode, scale: self.scale as f32, _pad: [0; 2] };
        self.queue.write_buffer(&self.disp_uni, 0, bytemuck::bytes_of(&u));
        let view = frame.texture.create_view(&Default::default());
        let mut enc = self.device.create_command_encoder(&Default::default());
        {
            let mut pass = enc.begin_render_pass(&wgpu::RenderPassDescriptor {
                label: Some("disp"),
                color_attachments: &[Some(wgpu::RenderPassColorAttachment {
                    view: &view,
                    depth_slice: None,
                    resolve_target: None,
                    ops: wgpu::Operations { load: wgpu::LoadOp::Clear(wgpu::Color::BLACK), store: wgpu::StoreOp::Store },
                })],
                depth_stencil_attachment: None,
                timestamp_writes: None,
                occlusion_query_set: None,
                multiview_mask: None,
            });
            // La proporción de la tele (4:3), con bandas negras; la VRAM entera, 2:1.
            let aspect = if sh.vram != 0 {
                2.0
            } else if sh.wide != 0 && sh.rgb24 == 0 {
                16.0 / 9.0
            } else {
                4.0 / 3.0
            };
            let (w, h) = (width as f32, height as f32);
            let (vw, vh) = if w / h > aspect { (h * aspect, h) } else { (w, w / aspect) };
            // Para el filtro de las texturas lejanas del siguiente fotograma: cuánto se reduce.
            let per_px = if mode == 0 {
                [(src[2] * self.scale as f32 / vw).max(1.0), (src[3] * self.scale as f32 / vh).max(1.0)]
            } else {
                [1.0, 1.0]
            };
            if (per_px[0] - self.per_px[0]).abs() > 0.01 || (per_px[1] - self.per_px[1]).abs() > 0.01 {
                self.per_px = per_px;
                let d = DrawUni { size: [(VRAM_W as u32 * self.scale) as f32, (VRAM_H as u32 * self.scale) as f32], flags: self.draw_flags, pad: 0, per_px };
                self.queue.write_buffer(&self.draw_uni, 0, bytemuck::bytes_of(&d));
            }
            pass.set_viewport((w - vw) / 2.0, (h - vh) / 2.0, vw, vh, 0.0, 1.0);
            pass.set_pipeline(&self.disp_pipe);
            pass.set_bind_group(0, &self.disp_bg, &[]);
            pass.draw(0..3, 0..1);
        }
        self.queue.submit([enc.finish()]);
        self.queue.present(frame);
    }

    /// La zona de `hires` que se enseña (0RGB), o `None` si se enseña otra cosa.
    fn capture(&mut self, sh: &Show) -> Option<(Vec<u32>, u32, u32)> {
        if sh.vram == 0 && (sh.rgb24 != 0 || sh.enabled == 0) {
            return None;
        }
        self.flush();
        let s = self.scale;
        let (x, y, w, h) = if sh.vram != 0 {
            (0, 0, VRAM_W as u32, VRAM_H as u32)
        } else {
            let x = sh.x.clamp(0, VRAM_W as i32 - 1) as u32;
            let y = sh.y.clamp(0, VRAM_H as i32 - 1) as u32;
            let w = (sh.w.clamp(1, VRAM_W as i32) as u32).min(VRAM_W as u32 - x);
            let h = (sh.h.clamp(1, VRAM_H as i32) as u32).min(VRAM_H as u32 - y);
            (x, y, w, h)
        };
        let (pw, ph) = (w * s, h * s);
        let row = (pw * 4).next_multiple_of(256);
        let buf = self.device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("captura"),
            size: (row * ph) as u64,
            usage: wgpu::BufferUsages::COPY_DST | wgpu::BufferUsages::MAP_READ,
            mapped_at_creation: false,
        });
        let mut enc = self.device.create_command_encoder(&Default::default());
        enc.copy_texture_to_buffer(
            wgpu::TexelCopyTextureInfo {
                texture: &self.hires,
                mip_level: 0,
                origin: wgpu::Origin3d { x: x * s, y: y * s, z: 0 },
                aspect: wgpu::TextureAspect::All,
            },
            wgpu::TexelCopyBufferInfo {
                buffer: &buf,
                layout: wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(row), rows_per_image: None },
            },
            wgpu::Extent3d { width: pw, height: ph, depth_or_array_layers: 1 },
        );
        self.queue.submit([enc.finish()]);
        let slice = buf.slice(..);
        slice.map_async(wgpu::MapMode::Read, |_| {});
        let _ = self.device.poll(wgpu::PollType::wait_indefinitely());
        let Ok(data) = slice.get_mapped_range() else { return None };
        let mut out = Vec::with_capacity((pw * ph) as usize);
        for yy in 0..ph as usize {
            let r = &data[yy * row as usize..];
            for xx in 0..pw as usize {
                // Rgb10a2: R en los bits 0-9, G en 10-19, B en 20-29.
                let p = u32::from_le_bytes(r[xx * 4..xx * 4 + 4].try_into().unwrap());
                let c = |k: u32| ((p >> (k * 10)) & 0x3FF) >> 2;
                out.push((c(0) << 16) | (c(1) << 8) | c(2));
            }
        }
        drop(data);
        buf.unmap();
        Some((out, pw, ph))
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Lo que llama moh.exe: su GPU por software, después de pintar lo mismo en la VRAM de la consola, y su ventana.

/// `n` vértices (de tres en tres) con el modo dado.
#[no_mangle]
pub unsafe extern "C" fn gfx_triangles(m: *const Mode, vs: *const Vert, n: usize) {
    if let Some(g) = gfx() {
        g.tris(&*m, std::slice::from_raw_parts(vs, n));
    }
}

/// Un rectángulo o sprite: (x, y) arriba a la izquierda, con su textura desde (u, v).
#[no_mangle]
#[allow(clippy::too_many_arguments)]
pub unsafe extern "C" fn gfx_rect(m: *const Mode, x: i32, y: i32, w: i32, h: i32, color: u32, u: i32, v: i32) {
    if let Some(g) = gfx() {
        g.quad(&*m, x as f32, y as f32, w as f32, h as f32, color, (u as f32, v as f32));
    }
}

/// Una línea de un píxel de la consola de ancho.
#[no_mangle]
pub unsafe extern "C" fn gfx_line(m: *const Mode, a: Vert, b: Vert) {
    let Some(g) = gfx() else { return };
    let (a, b) = (Vert { x: a.x + 0.5, y: a.y + 0.5, ..a }, Vert { x: b.x + 0.5, y: b.y + 0.5, ..b });
    let (dx, dy) = (b.x - a.x, b.y - a.y);
    let len = (dx * dx + dy * dy).sqrt().max(1e-3);
    let (nx, ny) = (-dy / len * 0.5, dx / len * 0.5);
    let (ex, ey) = (dx / len * 0.5, dy / len * 0.5);
    let p = |v: &Vert, sx: f32, sy: f32| Vert { x: v.x + sx, y: v.y + sy, ..*v };
    let (a0, a1) = (p(&a, nx - ex, ny - ey), p(&a, -nx - ex, -ny - ey));
    let (b0, b1) = (p(&b, nx + ex, ny + ey), p(&b, -nx + ex, -ny + ey));
    g.tris(&*m, &[a0, a1, b0, a1, b0, b1]);
}

/// Relleno (0x02, `ClearImage`, el fondo de `PutDrawEnv`): sin área de dibujo ni semitransparencia.
#[no_mangle]
pub extern "C" fn gfx_fill(x: i32, y: i32, w: i32, h: i32, color: u32) {
    if let Some(g) = gfx() {
        let m = Mode {
            area: [0, 0, VRAM_W as i32 - 1, VRAM_H as i32 - 1],
            textured: 0,
            clut: 0,
            tpx: 0,
            tpy: 0,
            depth: 0,
            win: 0,
            semi: -1,
            raw: 0,
            hud: 0,
            zbuf: -1,
            fog: [0.0; 3],
            fog_color: 0,
            light: [0.0; 4],
        };
        g.quad(&m, x as f32, y as f32, w as f32, h as f32, color, (0.0, 0.0));
    }
}

/// `MoveImage`.
#[no_mangle]
pub extern "C" fn gfx_copy(sx: i32, sy: i32, w: i32, h: i32, dx: i32, dy: i32) {
    if let Some(g) = gfx() {
        g.copy(sx, sy, w, h, dx, dy);
    }
}

/// Lo que se ha subido a la VRAM (`LoadImage`, una orden 0xA0): de la VRAM de la consola a la grande.
#[no_mangle]
pub extern "C" fn gfx_upload(x: i32, y: i32, w: i32, h: i32) {
    if let Some(g) = gfx() {
        g.blit(x, y, w, h);
    }
}

/// Antes de `DrawOTag`: las texturas, al día.
#[no_mangle]
pub extern "C" fn gfx_begin_draw() {
    if let Some(g) = gfx() {
        g.sync_native();
        g.clear_depth = true;
    }
}

/// Después de `DrawOTag` o `DrawPrim`.
#[no_mangle]
pub extern "C" fn gfx_end_draw() {
    if let Some(g) = gfx() {
        g.flush();
    }
}

/// Pinta la pantalla en la ventana (de `width`×`height`).
#[no_mangle]
pub unsafe extern "C" fn gfx_present(sh: *const Show, width: u32, height: u32) {
    if let Some(g) = gfx() {
        g.present(&*sh, width, height);
    }
}

/// Copia en `out` (hasta `cap` píxeles 0RGB) lo que se enseña, a la resolución de `hires`; deja el tamaño en `w` y `h`.
/// Devuelve 0 si no puede (se enseña un vídeo de 24 bits, la pantalla apagada o no cabe).
#[no_mangle]
pub unsafe extern "C" fn gfx_capture(sh: *const Show, out: *mut u32, cap: usize, w: *mut u32, h: *mut u32) -> u32 {
    let Some(g) = gfx() else { return 0 };
    let Some((buf, cw, ch)) = g.capture(&*sh) else { return 0 };
    *w = cw;
    *h = ch;
    if buf.len() > cap {
        return 0;
    }
    std::ptr::copy_nonoverlapping(buf.as_ptr(), out, buf.len());
    1
}
