#!/bin/sh
# Builds every core and collects the .nro files in out/
# Usage: ./build_all.sh            (Switch 1)
#        ./build_all.sh SWITCH2=1  (Switch 2)
set -e
mkdir -p out
for pair in genesis:genesis snes9x:snes nes:nes gb:gb fbneo:arcade; do
    core=${pair%%:*}; app=${pair##*:}
    echo "=== building $app.nro (CORE=$core) ==="
    make clean >/dev/null
    make CORE=$core "$@" -j"$(nproc)"
    mv "$app.nro" out/
done
make clean >/dev/null
echo "Done. Apps are in out/:"
ls -l out/*.nro
