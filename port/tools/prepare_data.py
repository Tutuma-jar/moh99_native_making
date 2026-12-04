"""Saca con splat, desde disc/extracted, lo que el puerto necesita del juego y el C no tiene: los datos de cada
ejecutable (`port/gen/asm/<exe>/data/*.data.s`) y el `.rodata` de cada unidad (`port/gen/asm/<exe>/nonmatchings/…`).

Funciona en Windows y en Linux, sin el toolchain de PS1: solo hace falta uv, que pone Python y splat con la versión
fijada en tools/requirements.txt:

    uv run --no-project --python 3.12 --with "splat64[mips]==0.50.1" python port/tools/prepare_data.py

(port/crates/moh/build.rs lo lanza solo cuando falta o cuando cambian config/*.yaml o config/symbols*.txt.)

Usa los mismos config/*.yaml que el build matching, con las rutas de salida cambiadas a port/gen: no toca asm/, src/ ni
build/. Todo lo que escribe sale del disco del juego, y port/gen/ no se sube nunca.
"""

import hashlib
import shutil
import subprocess
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
GEN = ROOT / "port" / "gen"
WORK = GEN / "splat"
STAMP = GEN / "asm" / "inputs.sha1"

# (yaml de splat, nombre de su directorio en port/gen/asm, como el asm_path del build matching)
EXES = [
    ("slus_009.74", "main"),
    ("shell", "shell"),
    ("level", "level"),
    ("level2p", "level2p"),
]


def fail(msg: str) -> None:
    print(f"prepare_data: {msg}", file=sys.stderr)
    sys.exit(1)


def inputs_hash() -> str:
    """Huella de lo que decide la salida: la config de splat, los símbolos y este script."""
    h = hashlib.sha1()
    files = sorted((ROOT / "config").glob("*.yaml")) + sorted((ROOT / "config").glob("symbols*.txt"))
    for p in [*files, Path(__file__)]:
        h.update(p.name.encode())
        h.update(p.read_bytes().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def check_disc() -> None:
    """Los cuatro ejecutables tienen que ser los de la versión USA (config/checksums.sha1)."""
    for line in (ROOT / "config" / "checksums.sha1").read_text().splitlines():
        if not line.strip():
            continue
        want, rel = line.split()
        path = ROOT / rel
        if not path.exists():
            fail(f"falta {rel}: extrae el disco en disc/extracted (README)")
        got = hashlib.sha1(path.read_bytes()).hexdigest()
        if got != want:
            fail(f"{rel} no es el de la versión USA (sha1 {got}, se esperaba {want})")


def run_splat(name: str, asm_dir: str) -> None:
    with open(ROOT / "config" / f"{name}.yaml", encoding="utf-8") as f:
        cfg = yaml.safe_load(f)
    o = cfg["options"]
    work = WORK / name
    o["base_path"] = str(ROOT)
    o["asm_path"] = f"port/gen/asm/{asm_dir}"
    o["src_path"] = f"port/gen/splat/{name}/src"  # splat crea aquí los .c que no encuentra; no se usan
    o["build_path"] = f"port/gen/splat/{name}/build"
    o["ld_script_path"] = f"port/gen/splat/{name}/{name}.ld"
    o["elf_path"] = f"port/gen/splat/{name}/{name}.elf"
    o["create_asm_dependencies"] = False
    for k in ("undefined_syms_auto_path", "undefined_funcs_auto_path"):
        if k in o:
            o[k] = f"port/gen/splat/{name}/{Path(o[k]).name}"
    work.mkdir(parents=True, exist_ok=True)
    shutil.rmtree(ROOT / o["asm_path"], ignore_errors=True)
    yml = work / f"{name}.yaml"
    yml.write_text(yaml.safe_dump(cfg, sort_keys=False), encoding="utf-8")
    log = work / "splat.log"
    with open(log, "w", encoding="utf-8") as out:
        r = subprocess.run([sys.executable, "-m", "splat", "split", str(yml)], cwd=ROOT, stdout=out,
                           stderr=subprocess.STDOUT)
    if r.returncode != 0:
        fail(f"splat falló con {name} (ver {log})")
    n = sum(1 for _ in (ROOT / o["asm_path"]).rglob("*.s"))
    print(f"prepare_data: {name}: {n} archivos en {o['asm_path']}")


def main() -> int:
    want = inputs_hash()
    if STAMP.exists() and STAMP.read_text().strip() == want and "--force" not in sys.argv:
        print("prepare_data: port/gen/asm ya está al día")
        return 0
    check_disc()
    for name, asm_dir in EXES:
        run_splat(name, asm_dir)
    STAMP.write_text(want + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
