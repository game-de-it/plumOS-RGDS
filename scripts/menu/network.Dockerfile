FROM plumos-rgds-builder:bookworm
RUN apt-get update && apt-get install -y --no-install-recommends \
    wpasupplicant dropbear-bin openssh-sftp-server samba samba-vfs-modules samba-common-bin \
    && rm -rf /var/lib/apt/lists/*
