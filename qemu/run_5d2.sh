#!/bin/bash
# Arranca la 5D2 emulada en qemu-eos dentro del contenedor Linux (colima).
# Pantalla por VNC: abrir vnc://127.0.0.1:5901 (Compartir Pantalla), clave: 5d2ml
# Monitor de qemu: telnet localhost 4444 (o screenshot.sh).
#
# Uso: ./run_5d2.sh [boot|noboot]   (boot = carga nuestro autoexec.bin)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"   # carpeta 5d/
MODE="${1:-boot}"
BOOT=1; [ "$MODE" = "noboot" ] && BOOT=0

docker rm -f qemu5d2 >/dev/null 2>&1 || true
docker run -d --name qemu5d2 -p 127.0.0.1:5901:5900 -p 127.0.0.1:4444:4444 \
  -v "$ROOT":/work -w /work/qemu-run qemu-eos-env \
  bash -c "QEMU_EOS_IGNORE_DECODE_ERR=1 QEMU_EOS_WORKDIR=/work/roms /work/qemu-eos-build/arm-softmmu/qemu-system-arm \
    -drive if=sd,file=/work/qemu-run/sd.qcow2 \
    -drive if=ide,file=/work/qemu-run/cf.qcow2 \
    -M 5D2,firmware=boot=$BOOT \
    -display vnc=0.0.0.0:0,password \
    -monitor telnet:0.0.0.0:4444,server,nowait \
    -serial file:/work/qemu-run/serial.log \
    > /work/qemu-run/qemu.log 2>&1"
# poner clave VNC (el cliente de macOS no funciona con VNC sin clave)
for i in $(seq 1 20); do
  sleep 1
  "$(dirname "$0")/qemu_cmd.py" change vnc password 5d2ml >/dev/null 2>&1 && break
done
echo "qemu corriendo (boot=$BOOT). Pantalla: vnc://127.0.0.1:5901  clave: 5d2ml"
