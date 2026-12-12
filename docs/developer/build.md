# Build the RG DS SD image

[日本語](build.ja.md) · [Guide index](README.md)

## Choose a build

Run commands from the repository root. Replace `/path/to/…` with absolute paths on the host. Docker must support Linux/ARM64 containers.

- **Full build** uses Anbernic’s official RG DS Linux image (`rgds_sdcard_20261009.img.gz`) and a plumOS-RK3566 workspace containing the outputs below. A source checkout alone lacks these `output/` artifacts.
- **Rebuilding a candidate** takes the System from a verified raw plumOS-RGDS image (seed) and combines it with the specified runtime. Supply the official image separately for boot assets.

## Main full-build inputs

[The build script](../../scripts/build-image.sh) resolves these paths from the plumOS-RK3566 workspace root.

- `output/v0.2.2-release-work/plumOS-RK3566-v0.2.2.img`
- `output/rgb30-v022/pinned-frontend-final/source/src/frontend/`
- `output/rgb30-v022/pinned-frontend-final/source/src/services/`
- `output/splash-handoff/assets/boot-splash.xrgb`
- `output/rg-arc-runtime/bubble/output/build/picoarch-bubble/plumOS-V90S/build/picoarch-v90s/`
- `output/rg-arc-runtime/bubble/output/build/retroarch-bubble-v1.22.2/config.mk`
- `prototype/boot-system/power.c`

The full build uses the RK3566 recipe for PPSSPP 2.0. To reuse a verified build, point `PLUMOS_PPSSPP20_BUILD` to the recipe's `runtime/` output directory.

## Build

```bash
bash scripts/build-image.sh /path/to/plumOS-RK3566 /path/to/official-rgds.img.gz
```

## Rebuild a candidate

To assemble a release from an existing RG DS seed and a verified runtime, set `VERSION` to the candidate's base version, then run the release builder. The scripts write the raw IMG, gzip archive, and checksums to `output/` by default. Set `RGDS_RELEASE_OUTPUT` to a separate directory to keep an earlier build.

Pass the uncompressed plumOS-RGDS `.img` first, the FE and emulator archive `plumOS-RGDS-runtime.squashfs` with `RUNTIME_ABI` set to `rgds-plumos-v1` second, and the official `.img.gz` third. Use an empty destination because the builder stops when it finds existing outputs for this version. Run the Docker build line if the builder image is missing.

```bash
docker build --platform linux/arm64 -t plumos-rgds-builder:bookworm - < scripts/Dockerfile
export RGDS_RELEASE_OUTPUT="$PWD/output/candidate"
bash scripts/build-release-image.sh /path/to/rgds-seed.img \
  /path/to/plumOS-RGDS-runtime.squashfs /path/to/official-rgds.img.gz
```

The release image builder also rebuilds the game launcher from the pinned frontend source. If plumOS-RK3566 is in a different location, set `PLUMOS_REFERENCE_FRONTEND_SOURCE` to the pinned checkout's `src/frontend` directory.

## Verify the outputs

The `.img.sha256` manifest from `scripts/pack-image.sh` covers both the raw and compressed images. For v0.1.0, check that both entries report `OK`. The final command extracts the compressed image entry for distribution.

```bash
cd "${RGDS_RELEASE_OUTPUT:-$PWD/output}"
shasum -a 256 -c plumOS-RGDS-v0.1.0.img.sha256
grep '  plumOS-RGDS-v0\.1\.0\.img\.gz$' plumOS-RGDS-v0.1.0.img.sha256 > plumOS-RGDS-v0.1.0.img.gz.sha256
```

Return to the repository root for [device checks](validation.md) and the [initial release checklist](release.md).
