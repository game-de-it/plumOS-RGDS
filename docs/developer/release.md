# Release verification

[日本語](release.ja.md) · [Guide index](README.md)

## Hardware checks

Test the exact candidate as described in [Device validation](validation.md).

## Release files

For the first v0.1.0 release, the asset list is the SD IMG, its gzip archive, and the SHA-256 manifest. Keep signed packages used for update testing in a separate validation directory. Check the release directory against this three-file list before uploading.

For a public runtime update, run [the release cleanup script](../../scripts/clean-release-runtime.sh) against a temporary, unpacked runtime before creating its SquashFS. It removes Pocket Native's title-specific test profiles and ROM fingerprint manifest. The update manifest is a line with `<SHA-256> rgds-plumos-v1`. Sign it with Ed25519 and verify it against the public key embedded in the release IMG. Package the three files under `Updates/` using the [user guide's exact filenames](../user/updates.md). Runtime updates target the SquashFS bundle. Kernel, boot and System changes require a new IMG.

Before publishing, inspect both the IMG contents and all Git history that will ship. Keep local build output, private keys, ROMs, personal BIOS dumps, and saves out of the published source and assets. Verify third-party provenance and redistribution terms for the actual shipped files. The ARMSX2 `patches.zip` provenance and redistribution status are documented separately. [ARMSX2 patch archive (Japanese)](../plumos-rgds-design.md#playstation-2のゲームパッチ)
