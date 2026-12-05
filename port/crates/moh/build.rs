//! Compila el C del juego (src/) y sus datos (port/gen/asm, de splat) para i686 y los enlaza en moh.exe; el motor
//! (este crate) es moh_engine.dll.
//!
//! Pasos:
//! 0. port/tools/prepare_data.py (con uv) saca los datos con splat de disc/extracted si faltan o están viejos.
//! 1. Las unidades `game` de config/units.json: de los overlays (SHELL, LEVEL, LEVEL2P) todas menos las bibliotecas
//!    (`game_*` de SHELL); del SLUS solo `main_text2.c` (main, heap y CD). El resto del SLUS es el SDK y el dibujo en
//!    asm: lo pone Rust. Las de port/replaced.txt (ya reescritas en Rust) se compilan igual, como referencia, con
//!    sitio al principio de cada función para el salto a su versión en Rust (src/graft.rs).
//! 2. Se compilan con clang (`-DPORT -DPORTABLE`) y una cabecera forzada que renombra la libc del juego (`printf` →
//!    `psx_printf`…) y, en los overlays, mete sus datos en `.data$moh_<ov>_1`.
//! 3. Los `.data.s` de splat (MIPS) se traducen a asm de x86 (mismos bytes; los punteros, como reubicaciones).
//! 4. Cada overlay se enlaza con los demás en el mismo ejecutable: sus símbolos se renombran a `<ov>__nombre` con
//!    llvm-objcopy (LEVEL y LEVEL2P comparten casi todos los nombres).
//! 5. Lo que ningún objeto define y Rust tampoco exporta se genera como stub en Rust (`$OUT_DIR/stubs.rs`), que
//!    avisa la primera vez que se llama.
//! 6. moh.exe se enlaza aquí, con link.exe: solo el juego, que así no se mueve aunque cambie el motor.
//! 7. Los símbolos de moh.exe, en su dirección, para que el motor los vea (cabs.o).

use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;

/// Grupo de compilación: un overlay o el SLUS.
struct Group {
    /// Nombre en units.json.
    exe: &'static str,
    /// Prefijo de sus símbolos (None: el SLUS, sin prefijo).
    prefix: Option<&'static str>,
    /// Nombre de su sección de datos (`.data$moh_<sect>_1`, entre las marcas `port_ov_<sect>_start` y `_end`).
    sect: &'static str,
    /// Directorio de sus datos en port/gen/asm.
    data_dir: &'static str,
}

const GROUPS: &[Group] = &[
    Group { exe: "slus_009.74", prefix: None, sect: "main", data_dir: "main" },
    Group { exe: "shell", prefix: Some("shell"), sect: "shell", data_dir: "shell" },
    Group { exe: "level", prefix: Some("level"), sect: "level", data_dir: "level" },
    Group { exe: "level2p", prefix: Some("level2p"), sect: "level2p", data_dir: "level2p" },
];

/// Funciones de la libc del juego (PSY-Q) que chocarían con las de la CRT de Windows o que tienen que comportarse como
/// en la consola (`rand`): se renombran en todo el C del juego y las pone port/crates/moh/c/libc.c o Rust.
const LIBC_RENAMES: &[&str] =
    &["printf", "sprintf", "rand", "srand", "malloc", "calloc", "free", "main", "bzero", "memcpy", "memset"];

/// Entradas de los overlays que cita la tabla g_Overlays del SLUS.
const OVERLAY_ENTRIES: &[(&str, &str)] =
    &[("shell_entry", "shell"), ("level_entry", "level"), ("level2p_entry", "level2p")];

fn main() {
    let manifest = PathBuf::from(env("CARGO_MANIFEST_DIR"));
    let repo = manifest.join("../../..").canonicalize().expect("raíz del repositorio");
    let repo = strip_unc(&repo);
    let out = PathBuf::from(env("OUT_DIR"));
    let llvm = PathBuf::from(std::env::var("MOH_LLVM_BIN").unwrap_or_else(|_| "C:/Program Files/LLVM/bin".into()));
    let clang = llvm.join("clang.exe");
    let objcopy = llvm.join("llvm-objcopy.exe");
    let nm = llvm.join("llvm-nm.exe");
    let objdump = llvm.join("llvm-objdump.exe");
    for tool in [&clang, &objcopy, &nm, &objdump] {
        if !tool.exists() {
            panic!("no encuentro {} (instala LLVM o pon MOH_LLVM_BIN)", tool.display());
        }
    }
    let gen = repo.join("port/gen/asm");
    prepare_data(&repo);
    // Para que el ejecutable encuentre la imagen del disco (disc/*.bin) sin que haya que decírselo (psx/cd.rs).
    println!("cargo:rustc-env=MOH_REPO_DIR={}", repo.display());

    for p in ["src", "include", "config", "port/gen/asm/inputs.sha1", "port/replaced.txt", "port/tools/prepare_data.py"] {
        println!("cargo:rerun-if-changed={}", repo.join(p).display());
    }
    println!("cargo:rerun-if-changed=c");
    println!("cargo:rerun-if-changed=src");
    println!("cargo:rerun-if-env-changed=MOH_LLVM_BIN");
    println!("cargo:rerun-if-env-changed=MOH_TRACE");

    let units: serde_json::Value =
        serde_json::from_str(&std::fs::read_to_string(repo.join("config/units.json")).unwrap()).unwrap();
    let replaced: BTreeSet<String> = std::fs::read_to_string(repo.join("port/replaced.txt"))
        .unwrap_or_default()
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
        .map(String::from)
        .collect();

    let obj_root = out.join("obj");
    let _ = std::fs::remove_dir_all(&obj_root);

    // 1-2. C del juego.
    let mut jobs: Vec<(usize, PathBuf, PathBuf)> = Vec::new(); // (grupo, fuente, objeto)
    for (gi, g) in GROUPS.iter().enumerate() {
        let dir = obj_root.join(g.data_dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("port_force.h"), force_header(g)).unwrap();
        for u in units["units"].as_array().unwrap() {
            if u["exe"] != g.exe || u["category"] != "game" {
                continue;
            }
            let src = u["source"].as_str().unwrap();
            let name = Path::new(src).file_name().unwrap().to_str().unwrap();
            let keep = match g.exe {
                "slus_009.74" => name == "main_text2.c",
                "shell" => !name.starts_with("game_"),
                _ => true,
            };
            if !keep {
                continue;
            }
            jobs.push((gi, repo.join(src), dir.join(name.replace(".c", ".o"))));
        }
    }
    // La libc del juego y lo que el SLUS hacía en C llano: van con el SLUS, sin la cabecera forzada.
    let libc_obj = obj_root.join("main/port_libc.o");
    compile_c(&clang, &repo, &manifest.join("c/libc.c"), &libc_obj, None, &[]);

    run_parallel(&jobs, |(gi, src, obj)| {
        let g = &GROUPS[*gi];
        let force = obj_root.join(g.data_dir).join("port_force.h");
        // Las unidades reescritas en Rust: 5 bytes de NOP al principio de cada función, donde graft.rs pone el salto a
        // la versión en Rust, y sin integrar unas funciones en otras, para que cada una se pueda elegir por separado.
        let rel = src.strip_prefix(&repo).unwrap().to_string_lossy().replace('\\', "/");
        let extra: &[&str] =
            if replaced.contains(&rel) { &["-fpatchable-function-entry=5", "-fno-inline"] } else { &[] };
        compile_c(&clang, &repo, src, obj, Some(&force), extra);
    });

    // 3. Datos: los `.data` de cada ejecutable y el `.rodata` que cita cada unidad con INCLUDE_RODATA (los que quedan
    //    tras el preprocesador: una pasada con PORT_LIST_RODATA deja una marca por cada uno, include/include_asm.h).
    let rodata: std::sync::Mutex<BTreeSet<(usize, String)>> = Default::default();
    run_parallel(&jobs, |(gi, src, _)| {
        let force = obj_root.join(GROUPS[*gi].data_dir).join("port_force.h");
        for path in list_rodata(&clang, &repo, src, &force) {
            rodata.lock().unwrap().insert((*gi, path));
        }
    });
    let mut data_defs: BTreeSet<String> = BTreeSet::new(); // símbolos (sin `_`) que definen los datos
    let mut data_files: Vec<(usize, PathBuf)> = Vec::new();
    for (gi, g) in GROUPS.iter().enumerate() {
        for e in std::fs::read_dir(gen.join(g.data_dir).join("data")).unwrap() {
            let p = e.unwrap().path();
            if p.extension().map_or(false, |x| x == "s") {
                data_files.push((gi, p));
            }
        }
    }
    for (gi, path) in rodata.into_inner().unwrap() {
        // `asm/<exe>/nonmatchings/<unidad>/<símbolo>` → port/gen/asm/<exe>/nonmatchings/<unidad>/<símbolo>.s
        let p = repo.join("port/gen").join(format!("{path}.s"));
        if !p.exists() {
            panic!("falta {} (¿port/tools/prepare_data.sh?)", p.display());
        }
        data_files.push((gi, p));
    }
    for (_, p) in &data_files {
        data_defs.extend(data_labels(&std::fs::read_to_string(p).unwrap()));
    }
    // Lo que define el C (antes de renombrar), para saber qué referencias de los datos se quedan débiles.
    let mut c_defs: BTreeSet<String> = BTreeSet::new();
    for (_, _, obj) in &jobs {
        c_defs.extend(nm_symbols(&nm, &[obj.clone()], true));
    }
    c_defs.extend(nm_symbols(&nm, &[libc_obj.clone()], true));
    let mut all_defs: BTreeSet<String> = c_defs.clone();
    all_defs.extend(data_defs.iter().map(|s| format!("_{s}")));
    // Y lo que exporta el motor: moh.exe lo toma de moh_engine.dll, y link.exe no busca en una biblioteca de importación
    // lo que una referencia débil ya da por resuelto (a 0).
    let rust_defs = rust_exports(&manifest.join("src"));
    all_defs.extend(rust_defs.iter().map(|s| format!("_{s}")));

    let mut data_objs: Vec<(usize, PathBuf)> = Vec::new();
    for (gi, path) in &data_files {
        let g = &GROUPS[*gi];
        let section = format!(".data$moh_{}_1", g.sect);
        let asm = translate_data(&std::fs::read_to_string(path).unwrap(), &section, &all_defs, path);
        let stem = path.file_stem().unwrap().to_str().unwrap().replace('.', "_");
        let dir = obj_root.join(g.data_dir).join("data");
        std::fs::create_dir_all(&dir).unwrap();
        let s = dir.join(format!("{stem}.s"));
        let o = dir.join(format!("{stem}.o"));
        std::fs::write(&s, asm).unwrap();
        data_objs.push((*gi, o));
    }
    let asm_jobs: Vec<(PathBuf, PathBuf)> =
        data_objs.iter().map(|(_, o)| (o.with_extension("s"), o.clone())).collect();
    run_parallel(&asm_jobs, |(s, o)| assemble(&clang, s, o));
    // Marcas de principio y fin de los datos de cada grupo (port_overlay_load devuelve los de un overlay a su estado
    // inicial; replay.rs resume todos en la huella de cada retrazado).
    let mut marker_objs = Vec::new();
    for g in GROUPS {
        {
            let p = g.sect;
            let s = obj_root.join(g.data_dir).join("port_markers.s");
            let o = obj_root.join(g.data_dir).join("port_markers.o");
            std::fs::write(
                &s,
                format!(
                    ".section .data$moh_{p}_0,\"dw\"\n.globl _port_ov_{p}_start\n_port_ov_{p}_start:\n.long 0\n\
                     .section .data$moh_{p}_2,\"dw\"\n.globl _port_ov_{p}_end\n_port_ov_{p}_end:\n.long 0\n"
                ),
            )
            .unwrap();
            assemble(&clang, &s, &o);
            marker_objs.push(o);
        }
    }

    // 4. Prefijos de los overlays.
    for (gi, g) in GROUPS.iter().enumerate() {
        let objs: Vec<PathBuf> = jobs
            .iter()
            .filter(|j| j.0 == gi)
            .map(|j| j.2.clone())
            .chain(data_objs.iter().filter(|d| d.0 == gi).map(|d| d.1.clone()))
            .collect();
        let mut map = String::new();
        match g.prefix {
            Some(p) => {
                for s in nm_symbols(&nm, &objs, true) {
                    if s.starts_with("_port_") || s.starts_with("??") || s.starts_with("__") {
                        continue;
                    }
                    let bare = s.strip_prefix('_').unwrap_or(&s);
                    writeln!(map, "{s} _{p}__{bare}").unwrap();
                }
            }
            None => {
                for (entry, ov) in OVERLAY_ENTRIES {
                    writeln!(map, "_{entry} _{ov}__{entry}").unwrap();
                }
            }
        }
        let map_path = obj_root.join(g.data_dir).join("redefine.txt");
        std::fs::write(&map_path, &map).unwrap();
        run_parallel(&objs, |o| {
            let st = Command::new(&objcopy).arg(format!("--redefine-syms={}", map_path.display())).arg(o).status();
            assert!(st.map_or(false, |s| s.success()), "llvm-objcopy falló con {}", o.display());
        });
    }

    // 5. Stubs de lo que falta: las funciones, en Rust (avisan la primera vez); los datos, a cero en moh.exe.
    let mut objs: Vec<PathBuf> = jobs.iter().map(|j| j.2.clone()).collect();
    objs.extend(data_objs.iter().map(|d| d.1.clone()));
    objs.extend(marker_objs);
    objs.push(libc_obj);
    let defined = nm_symbols(&nm, &objs, true);
    let undefined = nm_undefined(&nm, &objs);
    let called = called_symbols(&objdump, &objs);
    let mut stubs = String::from("// Generado por build.rs: lo que el C del juego usa y aún no existe.\n");
    let mut missing_funcs = Vec::new();
    let mut missing_data = Vec::new();
    // Lo que moh.exe toma del motor (moh_engine.dll): las funciones de Rust que llama el C.
    let mut imports = vec!["moh_engine_main".to_string()];
    for sym in undefined.difference(&defined) {
        let Some(bare) = sym.strip_prefix('_') else { continue };
        if is_crt(bare) || EXE_DATA.iter().any(|d| d.0 == bare) {
            continue;
        }
        if rust_defs.contains(bare) {
            imports.push(bare.to_string());
        } else if called.contains(sym) {
            missing_funcs.push(bare.to_string());
            imports.push(bare.to_string());
        } else {
            missing_data.push(bare.to_string());
        }
    }
    for f in &missing_funcs {
        writeln!(
            stubs,
            "#[no_mangle] pub extern \"C\" fn {f}() -> u32 {{ crate::psx::stub_called(\"{f}\"); 0 }}"
        )
        .unwrap();
    }
    writeln!(stubs, "pub const MISSING_FUNCS: usize = {};", missing_funcs.len()).unwrap();
    writeln!(stubs, "pub const MISSING_DATA: &[&str] = &{missing_data:?};").unwrap();
    std::fs::write(out.join("stubs.rs"), stubs).unwrap();
    std::fs::write(
        out.join("missing.txt"),
        format!("funciones:\n{}\n\ndatos:\n{}\n", missing_funcs.join("\n"), missing_data.join("\n")),
    )
    .unwrap();

    // 6. moh.exe: el juego solo (su C, su libc, sus datos, su RAM y su scratchpad), sin nada de Rust, para que todo lo
    //    que el juego ve (sus datos, su código, su montón y su pila) esté siempre en las mismas direcciones mientras el
    //    C no cambie: así una grabación hecha con un motor se compara huella a huella con la de otro (replay.rs). El
    //    motor va en moh_engine.dll, que moh.exe carga al arrancar: el C llama a sus funciones por la tabla de
    //    importación, y el motor ve los símbolos del C en su dirección fija (cabs.o, abajo).
    let exe_dir = obj_root.join("exe");
    std::fs::create_dir_all(&exe_dir).unwrap();
    // La memoria del juego que antes ponía Rust, y los datos que nadie define.
    let mut mem = String::from("# Generado por build.rs: la memoria del juego que no es de ningún objeto.\n.section .bss,\"bw\"\n");
    for (name, size) in EXE_DATA.iter().map(|(n, s)| (n.to_string(), *s)).chain(missing_data.iter().map(|d| (d.clone(), 4096))) {
        writeln!(mem, ".globl _{name}\n.p2align 4\n_{name}:\n.zero {size}").unwrap();
    }
    let mem_s = exe_dir.join("port_mem.s");
    let mem_o = exe_dir.join("port_mem.o");
    std::fs::write(&mem_s, mem).unwrap();
    assemble(&clang, &mem_s, &mem_o);
    // La entrada: la CRT de Windows llama a `main`, que le pasa el control al motor.
    let entry_c = exe_dir.join("port_entry.c");
    let entry_o = exe_dir.join("port_entry.o");
    std::fs::write(
        &entry_c,
        "/* Generado por build.rs. */\nvoid moh_engine_main(void);\nint main(void) {\n    moh_engine_main();\n    return 0;\n}\n",
    )
    .unwrap();
    let r = Command::new(&clang)
        .args(["--target=i686-pc-windows-msvc", "-O2", "-c"])
        .arg(&entry_c)
        .arg("-o")
        .arg(&entry_o)
        .output()
        .unwrap();
    assert!(r.status.success(), "clang falló con port_entry.c:\n{}", String::from_utf8_lossy(&r.stderr));
    // La biblioteca de importación de moh_engine.dll, sin la DLL (aún no existe: Cargo la compila después).
    let def = exe_dir.join("moh_engine.def");
    imports.sort();
    imports.dedup();
    std::fs::write(&def, format!("LIBRARY moh_engine.dll\nEXPORTS\n{}\n", imports.join("\n"))).unwrap();
    let imp_lib = exe_dir.join("moh_engine.lib");
    let r = Command::new(llvm.join("llvm-dlltool.exe"))
        .args(["-m", "i386", "-D", "moh_engine.dll", "-d"])
        .arg(&def)
        .arg("-l")
        .arg(&imp_lib)
        .output()
        .unwrap();
    assert!(r.status.success(), "llvm-dlltool falló:\n{}", String::from_utf8_lossy(&r.stderr));

    let profile_dir = out.ancestors().find(|p| p.file_name().is_some_and(|n| n == "build")).and_then(Path::parent);
    let profile_dir = strip_unc(profile_dir.expect("directorio del perfil (target/<triple>/<perfil>)"));
    let exe = profile_dir.join("moh.exe");
    let exe_map = profile_dir.join("moh.map");
    let link = cc::windows_registry::find_tool("i686-pc-windows-msvc", "link.exe").expect("link.exe (Visual Studio)");
    let mut cmd = link.to_command();
    // Base fija y por debajo de 16 MB, con la pila justo detrás: la tabla de ordenación guarda punteros de 24 bits
    // (include/gpu.h, addPrim) y el juego pone primitivas en la pila (Screen_ShowImage). Sin enlace incremental: la
    // dirección de cada función es la función (no un salto intermedio), que es donde graft.rs pone los suyos. /Brepro:
    // el mismo C da el mismo moh.exe, byte a byte (replay.rs compara la huella del ejecutable).
    cmd.args(["/NOLOGO", "/BASE:0x400000", "/FIXED", "/DYNAMICBASE:NO", "/LARGEADDRESSAWARE:NO", "/STACK:0x200000"])
        .args(["/INCREMENTAL:NO", "/SAFESEH:NO", "/SUBSYSTEM:CONSOLE", "/DEBUG", "/Brepro", "/OPT:NOREF", "/OPT:NOICF"])
        .arg(format!("/OUT:{}", exe.display()))
        .arg(format!("/MAP:{}", exe_map.display()));
    // Los objetos, en un archivo de respuesta (son demasiados para la línea de órdenes de Windows).
    let rsp = exe_dir.join("objs.rsp");
    let quoted = |p: &Path| format!("\"{}\"
", p.display());
    let list: String = [&entry_o].into_iter().chain(&objs).chain([&mem_o, &imp_lib]).map(|p| quoted(p)).collect();
    std::fs::write(&rsp, list).unwrap();
    cmd.arg(format!("@{}", rsp.display()))
        .args(["msvcrt.lib", "vcruntime.lib", "ucrt.lib", "legacy_stdio_definitions.lib", "kernel32.lib"]);
    let r = cmd.output().expect("link.exe");
    if !r.status.success() {
        panic!("link.exe falló con moh.exe:\n{}{}", String::from_utf8_lossy(&r.stdout), String::from_utf8_lossy(&r.stderr));
    }

    // 7. Los símbolos del C para el motor: cada uno, absoluto, en su dirección en moh.exe (que no se mueve). Van en
    //    cabs.o, que se enlaza con moh_engine.dll (y con las pruebas, que no los tocan). Hace falta lld-link
    //    (.cargo/config.toml): link.exe calcula mal los saltos relativos a un símbolo absoluto.
    let our_objs: BTreeSet<String> = objs
        .iter()
        .chain([&mem_o])
        .map(|o| o.file_name().unwrap().to_string_lossy().into_owned())
        .collect();
    // `@feat.00 = 1`: sin manejadores de excepciones, compatible con /SAFESEH.
    let mut cabs =
        String::from("# Generado por build.rs: los símbolos de moh.exe, en su dirección.\n.globl @feat.00\n@feat.00 = 1\n");
    let mut seen = BTreeSet::new();
    for (name, addr, obj) in map_publics(&exe_map) {
        if !our_objs.contains(&obj) || name.contains(['.', '@', '?', '$']) || !seen.insert(name.clone()) {
            continue;
        }
        writeln!(cabs, ".globl {name}\n{name} = {addr:#x}").unwrap();
    }
    let cabs_s = exe_dir.join("cabs.s");
    let cabs_o = exe_dir.join("cabs.o");
    std::fs::write(&cabs_s, cabs).unwrap();
    assemble(&clang, &cabs_s, &cabs_o);
    println!("cargo:rustc-link-arg={}", cabs_o.display());
    // moh_engine.dll también en una base fija: los saltos a los símbolos absolutos no se pueden reubicar.
    for a in ["/BASE:0x10000000", "/FIXED", "/DYNAMICBASE:NO"] {
        println!("cargo:rustc-link-arg-cdylib={a}");
    }
    println!("cargo:rustc-link-arg-cdylib=/MAP:{}", profile_dir.join("moh_engine.map").display());
}

/// La memoria del juego que pone moh.exe aunque la use el motor (nombre, bytes).
const EXE_DATA: &[(&str, usize)] = &[
    // El montón del juego (`InitHeap`): lo que en la consola era la RAM libre detrás del `.bss` del SLUS. El original
    // tenía 1 226 768 bytes; aquí sobra sitio. overlay.rs.
    ("port_ram", 4 << 20),
    // El scratchpad (1 KB de RAM rápida en 0x1F800000): src/level/level.h, SCRATCHPAD().
    ("g_PortScratchpad", 0x400),
    // psx/stream.rs.
    ("StCdIntrFlag", 4),
];

/// Los símbolos públicos de un mapa de link.exe: (nombre, dirección, objeto).
fn map_publics(map: &Path) -> Vec<(String, u32, String)> {
    let text = std::fs::read_to_string(map).expect("moh.map");
    let mut out = Vec::new();
    let mut in_publics = false;
    for l in text.lines() {
        if l.contains("Publics by Value") {
            in_publics = true;
            continue;
        }
        if l.trim_start().starts_with("entry point at") || l.contains("Static symbols") {
            in_publics = false;
        }
        if !in_publics {
            continue;
        }
        // ` 0001:0004b730       _CdMakePath                0044c730 f   main_text2.o`
        let f: Vec<&str> = l.split_whitespace().collect();
        if f.len() < 4 || !f[0].contains(':') {
            continue;
        }
        let Ok(addr) = u32::from_str_radix(f[2], 16) else { continue };
        if addr == 0 {
            continue;
        }
        out.push((f[1].to_string(), addr, f.last().unwrap().to_string()));
    }
    out
}

/// Saca con splat los datos del juego a port/gen/asm (port/tools/prepare_data.py, con uv). El script no hace nada si
/// ya están al día con config/*.yaml y config/symbols*.txt.
fn prepare_data(repo: &Path) {
    println!("cargo:rerun-if-env-changed=MOH_UV");
    let uv = std::env::var("MOH_UV").unwrap_or_else(|_| "uv".into());
    let run = || {
        Command::new(&uv)
            .args(["run", "--no-project", "--python", "3.12", "--with", "splat64[mips]==0.50.1", "python"])
            .arg(repo.join("port/tools/prepare_data.py"))
            .current_dir(repo)
            .output()
    };
    let out = match run() {
        Ok(o) => o,
        Err(e) => panic!(
            "no puedo ejecutar uv ({e}). Instálalo (winget install astral-sh.uv) o pon su ruta en MOH_UV: hace falta \
             para sacar con splat los datos del juego de disc/extracted"
        ),
    };
    // La primera vez, uv puede fallar al enlazar el Python que acaba de descargar aunque lo deje instalado: se reintenta.
    let out = if out.status.success() { out } else { run().unwrap() };
    if !out.status.success() {
        panic!(
            "port/tools/prepare_data.py falló:\n{}{}",
            String::from_utf8_lossy(&out.stdout),
            String::from_utf8_lossy(&out.stderr)
        );
    }
}

fn env(k: &str) -> String {
    std::env::var(k).unwrap_or_else(|_| panic!("falta {k}"))
}

/// `\\?\C:\...` (lo que da canonicalize en Windows) a `C:\...`, que clang entiende.
fn strip_unc(p: &Path) -> PathBuf {
    let s = p.display().to_string();
    PathBuf::from(s.strip_prefix(r"\\?\").unwrap_or(&s))
}

/// Cabecera que se incluye delante de cada unidad del juego.
fn force_header(g: &Group) -> String {
    let mut h = String::from("/* Generado por port/crates/moh/build.rs */\n#pragma once\n");
    for f in LIBC_RENAMES {
        writeln!(h, "#define {f} psx_{f}").unwrap();
    }
    writeln!(h, "#pragma data_seg(\".data$moh_{}_1\")", g.sect).unwrap();
    writeln!(h, "#pragma bss_seg(\".data$moh_{}_1\")", g.sect).unwrap();
    h
}

fn compile_c(clang: &Path, repo: &Path, src: &Path, obj: &Path, force: Option<&Path>, extra: &[&str]) {
    let mut c = Command::new(clang);
    // Objetivo GNU, no MSVC: es el mismo COFF y el mismo cdecl, pero con -mno-ms-bitfields los campos de bits se
    // reparten como en el gcc de MIPS (con MSVC, un `u8 x : 1` seguido de un `u32 y : 1` abre otra palabra y descoloca
    // las estructuras de los datos del disco, como EntityDef). clang no acepta ese reparto con el ABI de MSVC.
    c.args(["--target=i686-pc-windows-gnu", "-mno-ms-bitfields", "-c", "-O2", "-g", "-gcodeview", "-std=gnu89", "-fms-extensions"])
        // El juego cuenta con el desbordamiento de enteros de MIPS y con accesos que el C estricto no permite.
        .args(["-fwrapv", "-fno-strict-aliasing", "-fno-delete-null-pointer-checks", "-fno-builtin"])
        // Las variables locales que el juego no inicializa (o solo en parte, como el relleno de las estructuras) valen
        // 0, no lo que dejó en la pila el código de antes: si no, el juego no haría siempre lo mismo (src/replay.rs).
        .arg("-ftrivial-auto-var-init=zero")
        .args(["-DPORT", "-DPORTABLE", "-w"])
        .args(["-Wno-error=int-conversion", "-Wno-error=incompatible-function-pointer-types"])
        .args(["-Wno-error=implicit-function-declaration", "-Wno-error=implicit-int", "-Wno-error=return-type"])
        .arg("-I")
        .arg(repo.join("include"));
    c.args(extra);
    if let Some(f) = force {
        c.arg("-include").arg(f);
    }
    // MOH_TRACE=1: cada función del juego avisa al entrar (crash.rs guarda las últimas para el informe de caída).
    if std::env::var("MOH_TRACE").is_ok_and(|v| v == "1") {
        c.arg("-finstrument-functions-after-inlining");
    }
    c.arg(src).arg("-o").arg(obj);
    let o = c.output().expect("clang");
    if !o.status.success() {
        panic!("clang falló con {}:\n{}", src.display(), String::from_utf8_lossy(&o.stderr));
    }
}

/// Los `.rodata` que incluye una unidad (`asm/<exe>/nonmatchings/<unidad>/<símbolo>`), tras el preprocesador.
fn list_rodata(clang: &Path, repo: &Path, src: &Path, force: &Path) -> Vec<String> {
    let o = Command::new(clang)
        .args(["--target=i686-pc-windows-gnu", "-mno-ms-bitfields", "-E", "-P", "-std=gnu89", "-fms-extensions", "-w"])
        .args(["-DPORT", "-DPORTABLE", "-DPORT_LIST_RODATA"])
        .arg("-I")
        .arg(repo.join("include"))
        .arg("-include")
        .arg(force)
        .arg(src)
        .output()
        .expect("clang -E");
    if !o.status.success() {
        panic!("clang -E falló con {}:\n{}", src.display(), String::from_utf8_lossy(&o.stderr));
    }
    let text = String::from_utf8_lossy(&o.stdout);
    let mut out = Vec::new();
    for (i, _) in text.match_indices("PORT_RODATA_MARK") {
        let rest = &text[i..];
        let strs: Vec<&str> = rest.split('"').skip(1).step_by(2).take(2).collect();
        if let [folder, name] = strs[..] {
            out.push(format!("{folder}/{name}"));
        }
    }
    out
}

fn assemble(clang: &Path, s: &Path, o: &Path) {
    let r = Command::new(clang).args(["--target=i686-pc-windows-msvc", "-c"]).arg(s).arg("-o").arg(o).output().unwrap();
    if !r.status.success() {
        panic!("clang (asm) falló con {}:\n{}", s.display(), String::from_utf8_lossy(&r.stderr));
    }
}

fn run_parallel<T: Sync>(items: &[T], f: impl Fn(&T) + Sync) {
    let n = std::thread::available_parallelism().map_or(4, |n| n.get());
    let next = std::sync::atomic::AtomicUsize::new(0);
    std::thread::scope(|s| {
        for _ in 0..n {
            s.spawn(|| loop {
                let i = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                if i >= items.len() {
                    break;
                }
                f(&items[i]);
            });
        }
    });
}

/// Símbolos externos definidos (`defined`) de unos objetos, con su nombre COFF (`_x`).
fn nm_symbols(nm: &Path, objs: &[PathBuf], _defined: bool) -> BTreeSet<String> {
    let mut set = BTreeSet::new();
    for chunk in objs.chunks(64) {
        let o = Command::new(nm).args(["--defined-only", "--extern-only"]).args(chunk).output().unwrap();
        for l in String::from_utf8_lossy(&o.stdout).lines() {
            // `dirección tipo nombre`. Las referencias débiles (`.weak` de los datos del SLUS, tipo W/w/V/v) no definen
            // nada: si nadie más pone el símbolo, el enlazador lo deja en 0 y hace falta su stub.
            let mut it = l.split_whitespace().rev();
            let (Some(name), Some(kind)) = (it.next(), it.next()) else { continue };
            if matches!(kind, "W" | "w" | "V" | "v") || name.ends_with(':') {
                continue;
            }
            set.insert(name.to_string());
        }
    }
    set
}

/// Símbolos que algún objeto usa sin definir (sin contar las referencias débiles).
fn nm_undefined(nm: &Path, objs: &[PathBuf]) -> BTreeSet<String> {
    let mut set = BTreeSet::new();
    for chunk in objs.chunks(64) {
        let o = Command::new(nm).args(["--undefined-only"]).args(chunk).output().unwrap();
        for l in String::from_utf8_lossy(&o.stdout).lines() {
            let mut it = l.split_whitespace();
            if let (Some("U"), Some(sym)) = (it.next(), it.next()) {
                set.insert(sym.to_string());
            }
        }
    }
    set
}

/// Símbolos a los que se salta con `call` (reubicación REL32): funciones. El resto de lo que falta son datos.
fn called_symbols(objdump: &Path, objs: &[PathBuf]) -> BTreeSet<String> {
    let mut set = BTreeSet::new();
    for chunk in objs.chunks(64) {
        let o = Command::new(objdump).arg("-r").args(chunk).output().unwrap();
        for l in String::from_utf8_lossy(&o.stdout).lines() {
            let mut it = l.split_whitespace();
            if let (Some(_), Some("IMAGE_REL_I386_REL32"), Some(sym)) = (it.next(), it.next(), it.next()) {
                set.insert(sym.to_string());
            }
        }
    }
    set
}

/// Nombres que el crate exporta con `#[no_mangle]` (funciones `extern "C"` y `static`).
fn rust_exports(dir: &Path) -> BTreeSet<String> {
    let mut set = BTreeSet::new();
    let mut stack = vec![dir.to_path_buf()];
    while let Some(d) = stack.pop() {
        for e in std::fs::read_dir(&d).unwrap() {
            let p = e.unwrap().path();
            if p.is_dir() {
                stack.push(p);
            } else if p.extension().map_or(false, |x| x == "rs") {
                let text = std::fs::read_to_string(&p).unwrap();
                let mut pending = false;
                for line in text.lines() {
                    let t = line.trim();
                    if t.starts_with("#[no_mangle]") || t.starts_with("#[unsafe(no_mangle)]") {
                        pending = true;
                    }
                    if pending {
                        for kw in ["fn ", "static mut ", "static "] {
                            if let Some(i) = t.find(kw) {
                                if t.starts_with('#') && !t.contains(']') {
                                    continue;
                                }
                                let name: String = t[i + kw.len()..]
                                    .chars()
                                    .take_while(|c| c.is_alphanumeric() || *c == '_')
                                    .collect();
                                if !name.is_empty() && name != "mut" {
                                    set.insert(name);
                                    pending = false;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    set
}

/// Lo que pone la CRT de Windows (y lo que clang llama por su cuenta).
fn is_crt(s: &str) -> bool {
    matches!(
        s,
        "memcpy" | "memset" | "memmove" | "memcmp" | "strcpy" | "strlen" | "strcmp" | "strcat" | "strncpy" | "strncmp"
            | "toupper" | "tolower" | "atol" | "atoi" | "abs" | "labs" | "_fltused" | "_alldiv" | "_allmul"
            | "_allrem" | "_aulldiv" | "_aullrem" | "_allshl" | "_allshr" | "_aullshr" | "_ftol2" | "_ftol2_sse"
            | "__chkstk" | "_chkstk" | "vsprintf" | "vsnprintf" | "_vsnprintf" | "__stdio_common_vsprintf"
    ) || s.starts_with("__real@")
}

/// Etiquetas de datos (`dlabel X`) de un `.data.s` de splat.
fn data_labels(text: &str) -> Vec<String> {
    text.lines().filter_map(|l| l.trim().strip_prefix("dlabel ").map(|s| s.trim().to_string())).collect()
}

/// Traduce un `.data.s` de splat (sintaxis de gas para MIPS) a gas para x86 (COFF), con los mismos bytes.
/// `.word` → `.long`, `.align n` (2^n) → `.p2align n`; los punteros a símbolos que nadie define quedan débiles (0).
fn translate_data(text: &str, section: &str, all_defs: &BTreeSet<String>, path: &Path) -> String {
    let mut out = format!("# Generado por build.rs desde {}\n.section {section},\"dw\"\n", path.display());
    let mut weak: BTreeMap<String, ()> = BTreeMap::new();
    let mut body = String::new();
    for (n, raw) in text.lines().enumerate() {
        let line = strip_comment(raw);
        let t = line.trim();
        if t.is_empty() {
            continue;
        }
        let (dir, rest) = t.split_once(char::is_whitespace).map_or((t, ""), |(a, b)| (a, b.trim()));
        match dir {
            ".include" | ".section" | "nonmatching" | "enddlabel" => {}
            "dlabel" => writeln!(body, ".globl _{rest}\n_{rest}:").unwrap(),
            ".word" => {
                for v in rest.split(',') {
                    let v = v.trim();
                    if v.starts_with("0x") || v.starts_with('-') || v.chars().next().map_or(false, |c| c.is_ascii_digit()) {
                        writeln!(body, "    .long {v}").unwrap();
                    } else {
                        let (sym, off) = match v.find(|c| c == '+' || c == '-') {
                            Some(i) => (v[..i].trim(), v[i..].replace(' ', "")),
                            None => (v, String::new()),
                        };
                        let coff = format!("_{sym}");
                        if !all_defs.contains(&coff) {
                            weak.insert(coff.clone(), ());
                        }
                        writeln!(body, "    .long {coff}{off}").unwrap();
                    }
                }
            }
            ".short" | ".half" | ".hword" => writeln!(body, "    .short {rest}").unwrap(),
            ".byte" => writeln!(body, "    .byte {rest}").unwrap(),
            ".asciz" | ".ascii" => writeln!(body, "    {dir} {rest}").unwrap(),
            ".align" => writeln!(body, "    .p2align {rest}").unwrap(),
            ".space" | ".skip" => writeln!(body, "    .zero {rest}").unwrap(),
            _ => panic!("{}:{}: directiva de splat que no sé traducir: {t}", path.display(), n + 1),
        }
    }
    for w in weak.keys() {
        writeln!(out, ".weak {w}").unwrap();
    }
    out.push_str(&body);
    out
}

/// Quita los comentarios `/* … */` y `#` de una línea, sin tocar los que estén dentro de una cadena.
fn strip_comment(l: &str) -> String {
    let mut out = String::new();
    let mut in_str = false;
    let mut chars = l.chars().peekable();
    while let Some(c) = chars.next() {
        if in_str {
            out.push(c);
            if c == '\\' {
                if let Some(n) = chars.next() {
                    out.push(n);
                }
            } else if c == '"' {
                in_str = false;
            }
            continue;
        }
        match c {
            '"' => {
                in_str = true;
                out.push(c);
            }
            '/' if chars.peek() == Some(&'*') => {
                chars.next();
                while let Some(c2) = chars.next() {
                    if c2 == '*' && chars.peek() == Some(&'/') {
                        chars.next();
                        break;
                    }
                }
            }
            '#' => break,
            _ => out.push(c),
        }
    }
    out
}
