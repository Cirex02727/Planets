#!/usr/bin/env bash
set -e

BIN="./bin/Release/Linux/Planets"
if [[ ! -x "$BIN" ]]; then
    echo "Binario non trovato: $BIN (esegui prima release_build.sh)" >&2
    exit 1
fi

exec "$BIN" "$@"
