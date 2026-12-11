# Build the RG DS SD image

[日本語](build.ja.md) · [Guide index](README.md)

## Inputs

Use a host with Docker capable of running Linux/ARM64 containers. The full build expects the official RG DS Linux IMG and a prepared plumOS-RK3566 reference workspace. Check [the build entry point](../../scripts/build-image.sh) for the expected reference image, frontend sources and splash assets, PicoArch, and RetroArch paths. Those inputs must already exist in the reference workspace.

The full build uses the RK3566 recipe for PPSSPP 2.0. To reuse a verified build, point `PLUMOS_PPSSPP20_BUILD` to the recipe's `runtime/` output directory.

## Build

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

To assemble a release from an existing RG DS seed and a verified runtime, set `VERSION` to the candidate's base version, then run the release builder. The scripts write the raw IMG, gzip archive, and checksums to `output/` by default. Set `RGDS_RELEASE_OUTPUT` to a separate directory to keep an earlier build.

```bash
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

The release image builder also rebuilds the game launcher from the pinned frontend source. If plumOS-RK3566 is in a different location, set `PLUMOS_REFERENCE_FRONTEND_SOURCE` to the pinned checkout's `src/frontend` directory.

## Verify and package

Compare the raw IMG and gzip against the SHA-256 manifest and run [host verification](validation.md).

## Test images from a validated System

Use the release builder with a validated RG DS seed and a separate output directory for each candidate.

## Runtime update packages

See [release verification](release.md) for signing and the initial-release asset list.
