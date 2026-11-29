# 32-bit x86 host for the UTW-8 endian dump; the engine has no 64-bit build.
FROM debian:bookworm
ENV DEBIAN_FRONTEND=noninteractive
RUN dpkg --add-architecture i386 && apt-get update && apt-get install -y --no-install-recommends \
    cmake ninja-build g++-multilib libsdl2-dev:i386 && rm -rf /var/lib/apt/lists/*
