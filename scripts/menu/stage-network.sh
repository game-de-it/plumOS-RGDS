#!/bin/bash
set -euo pipefail
target=$1
install -d "$target/"{bin,lib/samba,libexec/samba,licenses}
dependencies() {
    ldd "$1" | awk '
        /not found/ {print > "/dev/stderr"; missing=1}
        /=> \// {print $3}
        /^[[:space:]]*\// {print $1}
        END {exit missing}
    ' | while read -r library; do
        case "${library##*/}" in
            ld-linux-*|libc.so.*|libm.so.*|libpthread.so.*|libdl.so.*|librt.so.*) continue ;;
        esac
        install -m644 "$library" "$target/lib/${library##*/}"
    done
}
for executable in curl wpa_supplicant wpa_cli dropbear dropbearkey smbd smbpasswd openssl unsquashfs fsck.fat; do
    origin=$(command -v "$executable")
    install -m755 "$origin" "$target/bin/$executable"
    dependencies "$origin"
done
install -m755 /usr/lib/openssh/sftp-server "$target/bin/sftp-server"
dependencies /usr/lib/openssh/sftp-server
for executable in /usr/libexec/samba/*; do
    install -m755 "$executable" "$target/libexec/samba/${executable##*/}"
    dependencies "$executable"
done
for name in curl wpasupplicant dropbear-bin samba samba-common-bin openssh-sftp-server openssl squashfs-tools dosfstools; do
    install -m644 "/usr/share/doc/$name/copyright" "$target/licenses/$name"
done
install -m644 /etc/ssl/certs/ca-certificates.crt "$target/ca-certificates.crt"
dpkg-query -W curl wpasupplicant dropbear-bin samba samba-common-bin openssh-sftp-server openssl squashfs-tools dosfstools > "$target/packages.txt"
