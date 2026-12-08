#!/bin/bash
set -euo pipefail
root=$1
work=$2
version=$3
stock=$4
destination=$5
artifact=plumOS-RGDS-v$version.img
storage_seed=$work/storage
mkdir -p "$storage_seed/user"
printf 'plumOS-RGDS v%s\n' "$version" > "$storage_seed/.plumos-rgds-seed"
# Modern ext4 features are constrained to the version of the retained kernel.
used_mib=$(du -sm "$root" | awk '{print $1}')
if [ -s "$work/rootfs-size-mib" ]; then
    read -r system_mib < "$work/rootfs-size-mib"
else
    system_mib=$(( (used_mib + 96 + 31) / 32 * 32 ))
fi
truncate -s "${system_mib}M" "$work/rootfs.ext4"
truncate -s 4096M "$work/storage.ext4"
mkfs.ext4 -q -F -L rootfs -O '^orphan_file,^metadata_csum_seed' -d "$root" "$work/rootfs.ext4"
mkfs.ext4 -q -F -L storage -O '^orphan_file,^metadata_csum_seed' -d "$storage_seed" "$work/storage.ext4"
e2fsck -fn "$work/rootfs.ext4"
e2fsck -fn "$work/storage.ext4"
python3 /project/scripts/assemble-image.py "$stock" "$work/rootfs.ext4" "$work/storage.ext4" "$work/$artifact"
sfdisk --verify "$work/$artifact"
sfdisk --dump "$work/$artifact"
gzip -n -3 -c "$work/$artifact" > "$work/$artifact.gz"
chmod 644 "$work/$artifact" "$work/$artifact.gz"
(cd "$work" && sha256sum "$artifact" "$artifact.gz" > "$artifact.sha256")
mv "$work/$artifact" "$work/$artifact.gz" "$work/$artifact.sha256" "$destination/"
