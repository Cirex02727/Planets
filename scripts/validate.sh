#!/usr/bin/env bash
set -euo pipefail

MODE="${1:-Debug}"
case "$MODE" in
    Debug|debug)
        BIN="./bin/Debug/Linux/Planets"
        ;;
    Release|release)
        BIN="./bin/Release/Linux/Planets"
        ;;
    *)
        echo "Uso: $0 [Debug|Release] [args...]" >&2
        exit 2
        ;;
esac
shift || true

if [[ ! -x "$BIN" ]]; then
    echo "Binario non trovato: $BIN" >&2
    exit 1
fi

exec "$BIN" --validate "$@"
