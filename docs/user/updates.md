# Updates

[日本語](updates.ja.md) · [Guide index](README.md)

**Installing v0.1.0 for the first time? [Write the SD card image](install.md).** The initial release has no update ZIP. The `.img.gz.sha256` file is for checking the compressed image on your computer.

## Installing a signed runtime update

1. Use these steps when a **signed RG DS runtime update ZIP** is available under [Releases](https://github.com/game-de-it/plumOS-RGDS/releases). Exit your game, [back up saves](storage.md#saves-and-backups) and extract that ZIP on your computer.
2. Place the three files from its `Updates` folder directly in `PLUMOS/Updates/`. If needed, create `Updates` beside `Roms`. Keep the filenames unchanged and avoid nesting `Updates/Updates/`.

   ```text
   plumOS-RGDS-runtime.squashfs
   plumOS-RGDS-runtime.sha256
   plumOS-RGDS-runtime.sig
   ```

3. If you removed the card, reinsert it and start the RG DS. Open **START → System Settings → System Update**. Keep the unit powered while the update verifies, stages the runtime, and reboots. The next boot promotes the new runtime and may take longer than usual.
4. Check the System and runtime versions in **System Settings → Information**. Runtime updates apply to the frontend and emulator bundle. The System version continues to identify the base image.

## Installing a new System image

For a kernel, boot or System update, back up the card and follow [the image installation steps](install.md).
