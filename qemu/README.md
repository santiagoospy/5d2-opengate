# qemu-eos para la 5D2 (macOS Apple Silicon)

qemu-eos (rama `qemu-eos-v4.2.1`) no corre nativo en Apple Silicon, así que se
compila y se ejecuta en un contenedor Linux con colima.

Estructura esperada (carpeta padre `5d/`):

    5d/magiclantern_simplified   este repo
    5d/qemu-eos                  clon de reticulatedpines/qemu-eos @ qemu-eos-v4.2.1
                                 + qemu-eos-ignore-decode-errors.patch
    5d/qemu-eos-build            build de qemu
    5d/qemu-docker/Dockerfile    imagen qemu-eos-env (debian bookworm + deps)
    5d/roms/5D2/ROM0.BIN, ROM1.BIN   dump de la cámara (NO subir a git)
    5d/qemu-run                  imágenes de tarjeta, logs, screenshots

Parche: la 5D2 en qemu-eos 4.2.1 aborta por lecturas/escrituras a hardware HDMI
no emulado. Con `QEMU_EOS_IGNORE_DECODE_ERR=1` se ignoran (se loguean).

Uso:

    ./build-5d2.sh
    docker run --rm -v <5d>:/work qemu-eos-env /work/magiclantern_simplified/qemu/make_disk_image.sh \
        /work/magiclantern_simplified/platform/5D2.212/build/magiclantern.zip /work/qemu-eos-build/qemu-img /work/qemu-run
    qemu/run_5d2.sh boot          # pantalla en vnc://127.0.0.1:5901 (clave 5d2ml)
    qemu/qemu_cmd.py sendkey delete   # botón borrar = menú ML
    qemu/qemu_cmd.py screendump /work/qemu-run/shot.ppm
    docker rm -f qemu5d2          # apagar
