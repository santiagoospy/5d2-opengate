#!/bin/bash
# Crea imagenes de tarjeta (sd.qcow2 / cf.qcow2) para qemu-eos a partir de
# un magiclantern.zip, usando qemu-img + mtools (sin guestmount).
# Pensado para correr dentro del contenedor qemu-eos-env.
#
# Uso: make_disk_image.sh <magiclantern.zip> <qemu-img> <dir_salida>
set -euo pipefail

ZIP="$(realpath "$1")"
QEMU_IMG="$(realpath "$2")"
OUT="$(realpath "$3")"
HERE="$(cd "$(dirname "$0")" && pwd)"
BASE_XZ="$HERE/../platform/sd.qcow2.xz"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

xz -dc "$BASE_XZ" > "$TMP/base.qcow2"
"$QEMU_IMG" convert -f qcow2 -O raw "$TMP/base.qcow2" "$TMP/card.img"

# offset de la primera particion (sectores de 512 bytes)
START=$(sfdisk -d "$TMP/card.img" | awk -F'[=,]' '/start=/{gsub(/ /,"",$2); print $2; exit}')
IMG="$TMP/card.img@@$((START * 512))"

mkdir "$TMP/files"
python3 -m zipfile -e "$ZIP" "$TMP/files"

mdel -i "$IMG" ::/autoexec.bin 2>/dev/null || true
mdeltree -i "$IMG" ::/ML 2>/dev/null || true
mcopy -s -o -i "$IMG" "$TMP/files/"* ::/

# opcional: EXTRA_DIR=<dir> copia su contenido a la raíz de la tarjeta
# (ej. ML/SETTINGS/opengate.en para cargar módulos sin pasar por el menú)
if [ -n "${EXTRA_DIR:-}" ] && [ -d "$EXTRA_DIR" ]; then
    mcopy -s -o -i "$IMG" "$EXTRA_DIR/"* ::/
fi

mkdir -p "$OUT"
"$QEMU_IMG" convert -f raw -O qcow2 "$TMP/card.img" "$OUT/sd.qcow2"
cp "$OUT/sd.qcow2" "$OUT/cf.qcow2"
echo "OK: $OUT/sd.qcow2 y $OUT/cf.qcow2"
mdir -i "$IMG" ::/
