FROM plumos-rgds-builder:bookworm
RUN apt-get update && apt-get install -y --no-install-recommends \
    libboost-container-dev libboost-iostreams-dev libboost-locale-dev libboost-regex-dev libboost-serialization-dev \
    libcrypto++-dev libfaad-dev libssl-dev libxxhash-dev libzstd-dev \
    spirv-tools spirv-headers glslang-dev glslang-tools zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
