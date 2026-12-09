# System layout

[日本語](architecture.ja.md) · [Guide index](README.md)

The RG DS boot chain uses the Anbernic SD loader, U-Boot, kernel, and device tree. The kernel mounts the plumOS System partition and runs the project's `/sbin/init` as PID 1. The frontend and emulator bundle is a SquashFS image mounted read-only. The first boot creates the user volume on the same SD card.

| Partition | Purpose |
| --- | --- |
| p1 `uboot` and p2 `boot` | Boot FIT images. The IMG builder blanks the lower LCD boot logo resource and verifies the boot inputs. |
| p3 `rootfs` | Read-only ext4 System with init, services and the factory runtime. |
| p4 `storage` | 4 GiB of ext4 for settings, writable runtime data and the active updated archive. |
| p5 `PLUMOS` | FAT32 user volume created on first boot. Holds ROMs, BIOS, artwork, and the update inbox. |

- [System and first boot](../../rootfs/usr/lib/plumos-rgds/)
- [Frontend integration](../../scripts/menu/) · [Nintendo DS](../../scripts/nds/) · [Nintendo 3DS](../../scripts/3ds/)
- [Detailed design and component provenance (Japanese)](../plumos-rgds-design.md)

The retained kernel mounts p3 and hands control to plumOS init. The boot path selects a validated runtime from p4, or uses the factory archive in p3. [Storage and updates](storage-and-updates.md)
