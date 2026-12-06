# x86_64 构建环境（本机 aarch64 不能编 MU/edk2）
# 用法：见 ci/build.sh
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential git python3 python3-venv python3-pip \
        uuid-dev nasm acpica-tools bison flex \
        gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
        device-tree-compiler ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# MU 构建链（stuart）
RUN python3 -m venv /opt/venv \
    && /opt/venv/bin/pip install --upgrade pip \
    && /opt/venv/bin/pip install edk2-pytool-library edk2-pytool-extensions
ENV PATH="/opt/venv/bin:\$PATH"

WORKDIR /work
# 说明：需要在容器内先把 MS_BASECORE 等依赖拉到 /work/MU_BASECORE
