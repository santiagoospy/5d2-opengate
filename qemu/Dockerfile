FROM debian:bookworm-slim
RUN apt-get update && apt-get install -qy --no-install-recommends \
    build-essential python3 pkg-config libglib2.0-dev libpixman-1-dev \
    libgtk-3-dev flex bison zip xz-utils git gdb-multiarch ca-certificates mtools fdisk \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
