# Stage 1 toolchain for ES-lite measurements (chameleon-gamecore).
# - native g++ / cmake for host-side checks
# - xPack riscv-none-elf-gcc 15.2.0-1 (newlib, libstdc++, rv32 multilibs)
# - QEMU 10.1.2 riscv32 user mode with TCG plugins (instruction count, cache model)
# Build:  docker build -t gamecore-stage1 docker
FROM debian:bookworm-slim

ARG XPACK_VER=15.2.0-1
ARG QEMU_VER=10.1.2

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config python3 python3-venv \
        libglib2.0-dev flex bison curl ca-certificates xz-utils file \
    && rm -rf /var/lib/apt/lists/*

# RISC-V bare-metal toolchain (checked against the published .sha file)
RUN cd /tmp \
    && curl -fsSLO https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v${XPACK_VER}/xpack-riscv-none-elf-gcc-${XPACK_VER}-linux-x64.tar.gz \
    && curl -fsSLO https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v${XPACK_VER}/xpack-riscv-none-elf-gcc-${XPACK_VER}-linux-x64.tar.gz.sha \
    && sha256sum -c xpack-riscv-none-elf-gcc-${XPACK_VER}-linux-x64.tar.gz.sha \
    && mkdir -p /opt && tar -xzf xpack-riscv-none-elf-gcc-${XPACK_VER}-linux-x64.tar.gz -C /opt \
    && mv /opt/xpack-riscv-none-elf-gcc-${XPACK_VER} /opt/riscv \
    && rm -f /tmp/xpack-*
ENV PATH=/opt/riscv/bin:$PATH

# QEMU riscv32 user mode + plugins
RUN cd /tmp \
    && curl -fsSLO https://download.qemu.org/qemu-${QEMU_VER}.tar.xz \
    && tar -xJf qemu-${QEMU_VER}.tar.xz \
    && cd qemu-${QEMU_VER} \
    && ./configure --prefix=/opt/qemu --target-list=riscv32-linux-user \
         --enable-plugins --disable-system --disable-tools --disable-docs \
         --disable-werror \
    && make -j"$(nproc)" \
    && make install \
    && mkdir -p /opt/qemu/plugins \
    && find build -name 'lib*.so' -path '*plugins*' -exec cp {} /opt/qemu/plugins/ \; \
    && ls -l /opt/qemu/plugins \
    && cd / && rm -f /tmp/qemu-${QEMU_VER}.tar.xz && mv /tmp/qemu-${QEMU_VER} /opt/qemu-src
ENV PATH=/opt/qemu/bin:$PATH

WORKDIR /work
