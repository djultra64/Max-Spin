#!/usr/bin/env bash
# Portable desktop entry point. Own work: djultra64.
set -euo pipefail
umask 077
launcher=$(readlink -f -- "${BASH_SOURCE[0]}")
root=$(dirname -- "$launcher")
if [[ ! -x "$root/portable-runtime/MaxSpin-Setup" ]]; then
    printf '%s\n' 'Max Spin setup is missing or cannot run. Extract the entire Linux package and keep execute permissions.' \
        'Falta el instalador de Max Spin o no se puede ejecutar. Extrae todo el paquete Linux y conserva los permisos de ejecución.' >&2
    exit 2
fi
exec "$root/portable-runtime/MaxSpin-Setup" "$@"
