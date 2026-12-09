#!/bin/bash
set -euo pipefail

archive=$1
network=$2
sources=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tar -xf "$archive" --strip-components=1 -C "$work"
patch -d "$work" -p1 < "$sources/utf8.patch"

# Build a dedicated FTP worker with its own directory-listing configuration.
cat > "$work/ftp.config" <<'CONFIG'
CONFIG_BUSYBOX=y
CONFIG_SHOW_USAGE=y
CONFIG_FTPD=y
CONFIG_FEATURE_FTPD_WRITE=y
CONFIG_FEATURE_FTPD_ACCEPT_BROKEN_LIST=y
CONFIG_FEATURE_FTPD_AUTHENTICATION=y
CONFIG_LS=y
CONFIG_FEATURE_LS_TIMESTAMPS=y
CONFIG_UNICODE_SUPPORT=y
CONFIG_SUBST_WCHAR=63
CONFIG_LAST_SUPPORTED_WCHAR=0
CONFIG_UNICODE_COMBINING_WCHARS=y
CONFIG_UNICODE_WIDE_WCHARS=y
CONFIG
make -C "$work" allnoconfig
while IFS= read -r setting; do
    option=${setting%%=*}
    sed -i "/^$option=/d; /^# $option is not set\$/d" "$work/.config"
    printf '%s\n' "$setting" >> "$work/.config"
done < "$work/ftp.config"
make -C "$work" oldconfig < <(yes '')
while IFS= read -r setting; do
    grep -Fxq "$setting" "$work/.config"
done < "$work/ftp.config"
make -C "$work" -j6
install -Dm755 "$work/busybox" "$network/bin/busybox-ftpd"
install -Dm644 "$work/LICENSE" "$network/licenses/busybox-ftpd"
crypt=$(ldd "$work/busybox" | awk '$1 == "libcrypt.so.1" && $3 ~ /^\// {print $3}')
install -Dm644 "$crypt" "$network/lib/libcrypt.so.1"
install -Dm644 /usr/share/doc/libcrypt1/copyright "$network/licenses/libcrypt1"
