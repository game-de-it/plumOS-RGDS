# plumOS-RGDS developer guide

[日本語](README.ja.md) · [Project home](../../README.md) · [User guide](../user/README.md)

[Architecture](#architecture) · [Build](#build) · [Device validation](#device-validation) · [Release process](#release-process)

## Architecture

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

## Build

Use a host with Docker capable of running Linux/ARM64 containers. The full build expects the official RG DS Linux IMG and a prepared plumOS-RK3566 reference workspace. Check [the build entry point](../../scripts/build-image.sh) for the expected reference image, frontend sources and splash assets, PicoArch, and RetroArch paths. Those inputs must already exist in the reference workspace.

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

To assemble a release from an existing RG DS seed and a verified runtime, set `VERSION` to the candidate's base version, then run the release builder. The scripts write the raw IMG, gzip archive, and checksums to `output/` by default. Set `RGDS_RELEASE_OUTPUT` to a separate directory to keep an earlier build.

```bash
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

## Device validation

Run the host verifier with the exact release candidate and the extracted signed update directory. The verifier uses a disposable copy of the IMG and exercises provisioning, signed runtime activation, rejection cases, and recovery.

```bash
bash scripts/verify-image.sh /path/to/plumOS-RGDS-v0.1.0.img \
  /path/to/Updates
```

Write the same IMG to a spare SD and confirm boot, provisioning, FE and USB ADB on the RG DS. Install the exact signed update from **System Update**. Confirm automatic reboot, active runtime version and hash, previous runtime backup, and preservation of ROMs and saves. For changes to launchers or display and audio paths, test the affected games for controls, menus, both displays where applicable, audio, and return to FE. [Device test record (Japanese)](../boot-test.ja.md)

## Release process

For the first v0.1.0 release, the asset list is the SD IMG, its gzip archive, and the SHA-256 manifest. Keep signed packages used for update testing in a separate validation directory. Check the release directory against this three-file list before uploading.

For a public runtime update, run [the release cleanup script](../../scripts/clean-release-runtime.sh) against a temporary, unpacked runtime before creating its SquashFS. It removes Pocket Native's title-specific test profiles and ROM fingerprint manifest. The update manifest is a line with `<SHA-256> rgds-plumos-v1`. Sign it with Ed25519 and verify it against the public key embedded in the release IMG. Package the three files under `Updates/` using the [user guide's exact filenames](../user/README.md#updates). Runtime updates target the SquashFS bundle. Kernel, boot and System changes require a new IMG.

Before publishing, inspect both the IMG contents and all Git history that will ship. Keep local build output, private keys, ROMs, personal BIOS dumps, and saves out of the published source and assets. Verify third-party provenance and redistribution terms for the actual shipped files. The ARMSX2 `patches.zip` provenance and redistribution status are documented separately. [ARMSX2 patch archive (Japanese)](../plumos-rgds-design.md#playstation-2のゲームパッチ)
