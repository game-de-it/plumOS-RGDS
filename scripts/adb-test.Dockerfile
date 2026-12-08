FROM plumos-rgds-builder:bookworm
RUN apt-get update && apt-get install -y --no-install-recommends qemu-system-arm linux-image-arm64 adb cpio && rm -rf /var/lib/apt/lists/*
