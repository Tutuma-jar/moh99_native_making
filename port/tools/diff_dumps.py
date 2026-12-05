"""Compara dos volcados de la memoria del juego (los `volcado_<n>/` de port/crates/moh/src/replay.rs) y dice qué
símbolos tienen bytes distintos.

    python port/tools/diff_dumps.py volcado_A volcado_B [--map moh.map] [--max 40]

Las regiones se comparan si tienen el mismo tamaño en los dos, byte a byte desde su principio (la RAM de sonido no
tiene dirección fija; las demás sí, en el mismo ejecutable). Cada tramo distinto sale con el símbolo público más
cercano por debajo (del mapa del enlazador, que build.rs deja junto a moh.exe) y los primeros bytes de cada lado.
"""

import argparse
import bisect
import re
from pathlib import Path

DEFAULT_MAP = Path(__file__).resolve().parents[1] / "target/i686-pc-windows-msvc/release/moh.map"


def load_regions(d: Path):
    out = {}
    for line in (d / "regiones.txt").read_text().splitlines():
        name, base, size = line.split()
        out[name] = (int(base, 16), int(size, 16))
    return out


def load_map(path: Path):
    syms = []
    pat = re.compile(r"^\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8})\s", re.I)
    in_publics = False
    for line in path.read_text(errors="replace").splitlines():
        if "Publics by Value" in line:
            in_publics = True
            continue
        if not in_publics:
            continue
        m = pat.match(line)
        if m and not m.group(1).startswith((".refptr", "__imp_")) and ".refptr" not in m.group(1):
            syms.append((int(m.group(2), 16), m.group(1)))
    syms.sort()
    return [a for a, _ in syms], [n for _, n in syms]


def runs(a: bytes, b: bytes, gap: int = 8):
    """Tramos [inicio, fin) donde a y b difieren (juntando los separados por menos de `gap` bytes iguales)."""
    out = []
    n = min(len(a), len(b))
    step = 4096
    for off in range(0, n, step):
        if a[off : off + step] == b[off : off + step]:
            continue
        for i in range(off, min(off + step, n)):
            if a[i] != b[i]:
                if out and i - out[-1][1] < gap:
                    out[-1][1] = i + 1
                else:
                    out.append([i, i + 1])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a", type=Path)
    ap.add_argument("b", type=Path)
    ap.add_argument("--map", type=Path, default=DEFAULT_MAP)
    ap.add_argument("--max", type=int, default=40, help="tramos como mucho por región")
    args = ap.parse_args()

    ra, rb = load_regions(args.a), load_regions(args.b)
    addrs, names = load_map(args.map) if args.map.exists() else ([], [])
    if not addrs:
        print(f"(sin mapa en {args.map}: solo desplazamientos)")

    def where(addr):
        i = bisect.bisect_right(addrs, addr) - 1
        return f"{names[i]}+{addr - addrs[i]:#x}" if i >= 0 else f"{addr:#010x}"

    for name in ra:
        if name not in rb:
            print(f"{name}: solo en {args.a}")
            continue
        if ra[name][1] != rb[name][1]:
            print(f"{name}: otro tamaño ({ra[name][1]:#x} / {rb[name][1]:#x}); no se compara")
            continue
        base, _ = ra[name]
        fixed = name != "spu"  # la RAM de sonido es un Vec de Rust: su dirección no dice nada
        da = (args.a / f"{name}.bin").read_bytes()
        db = (args.b / f"{name}.bin").read_bytes()
        diff = runs(da, db)
        if not diff:
            continue
        total = sum(e - s for s, e in diff)
        print(f"== {name}: {len(diff)} tramos, {total} bytes distintos")
        for s, e in diff[: args.max]:
            show = min(e - s, 16)
            print(f"  {where(base + s) if fixed else name:<48} +{s:#08x} {e - s:5} B  {da[s:s + show].hex(' ')}  |  {db[s:s + show].hex(' ')}")
        if len(diff) > args.max:
            print(f"  … y {len(diff) - args.max} tramos más")


if __name__ == "__main__":
    main()
