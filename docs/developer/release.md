# Release verification

[日本語](release.ja.md) · [Guide index](README.md)

## Hardware checks

Test the exact candidate as described in [Device validation](validation.md).

## Release files

For the first v0.1.0 release, attach `plumOS-RGDS-v0.1.0.img.gz` and its checksum file, `plumOS-RGDS-v0.1.0.img.gz.sha256`. Rebuilds of the initial release require these same two files. Keep the raw IMG and any previously built signed update test packages as local validation artifacts. Verify the two asset names and the SHA-256 before uploading.

For a public runtime update, run [the release cleanup script](../../scripts/clean-release-runtime.sh) against a temporary, unpacked runtime before creating its SquashFS. It removes Pocket Native's title-specific test profiles and the Azahar profile with AArch64 code recorded from a test ROM, including their ROM fingerprint data. Generate the NES test ROM on the build host for validation. The release IMG's first-time setup creates empty ROM directories.

## For a later runtime update

The update manifest is a line with `<SHA-256> rgds-plumos-v1`. Sign it with Ed25519 and verify it against the public key embedded in the release IMG. Package the three files under `Updates/` using the [user guide's exact filenames](../user/updates.md). Runtime updates target the SquashFS bundle. Kernel, boot and System changes require a new IMG.

## Checks for every release

The release keeps the frontend input and action logs, Mr.Boom startup diagnostics, and PPSSPP debugger assets shared with plumOS-RK3566. The release cleanup checks for RG DS-specific performance and input instrumentation in Pocket Native, Azahar and RetroArch. To rebuild a release from an older runtime seed, pass the directory containing the clean ARM64 RetroArch builds (`retroarch`, `retroarch-rgds`, `retroarch-vulkan`, and `retroarch-vulkan-3ds`), `azahar-rgds`, and `pocket-native` as the fourth argument to [the release image builder](../../scripts/build-release-image.sh).

Before publishing, inspect both the IMG contents and all Git history that will ship. Keep local build output, private keys, ROMs, personal BIOS dumps, and saves out of the published source and assets. Verify third-party provenance and redistribution terms for the actual shipped files. The ARMSX2 `patches.zip` provenance and redistribution status are documented separately. [ARMSX2 patch archive (Japanese)](../plumos-rgds-design.md#playstation-2のゲームパッチ)
