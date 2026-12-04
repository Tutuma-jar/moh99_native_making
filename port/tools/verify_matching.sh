#!/usr/bin/env bash
# Comprueba que los cambios del puerto (todos bajo #ifdef PORT) no tocan el build matching.
# Se ejecuta en WSL: copia include/ y src/ de este checkout (Windows, CRLF) a un clon Linux ya preparado
# (tools/setup.sh + configure.py hechos, con disc/), quita los CR y lanza ninja, que verifica los cuatro SHA-1.
#   uso: port/tools/verify_matching.sh [ruta del clon]   (por defecto ~/moh99_native_making)
set -euo pipefail
src="$(cd "$(dirname "$0")/../.." && pwd)"
dst="${1:-$HOME/moh99_native_making}"
for d in include src; do
    rsync -a --delete --checksum "$src/$d/" "$dst/$d/"
    find "$dst/$d" -type f \( -name '*.c' -o -name '*.h' -o -name '*.inc' \) -exec sed -i 's/\r$//' {} +
done
cd "$dst"
.venv/bin/ninja -j 4 | grep -E '^(OK|FAIL|ERROR)|error' || true
.venv/bin/ninja -j 4 > /dev/null && echo "MATCHING OK"
