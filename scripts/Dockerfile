FROM plumos-rk3566-runtime-tools:ec81d42
RUN apt-get update && apt-get install -y --no-install-recommends \
    udev libsdl1.2-dev libvulkan-dev clang lld llvm gcc-arm-linux-gnueabihf libc6-dev-armhf-cross \
    && rm -rf /var/lib/apt/lists/*
