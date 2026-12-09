# Updates

[日本語](updates.ja.md) · [Guide index](README.md)

## Installing a signed runtime update

1. Download the signed runtime update for **RG DS** and extract the ZIP.
2. Place the three files from its `Updates` folder directly in `PLUMOS/Updates/`. Keep their names and capitalization.

   ```text
   plumOS-RGDS-runtime.squashfs
   plumOS-RGDS-runtime.sha256
   plumOS-RGDS-runtime.sig
   ```

3. Open **START → System Settings → System Update**. Keep the unit powered while the update verifies, stages the runtime, and reboots. The next boot promotes the new runtime and may take longer than usual.
4. Check the System and runtime versions in **System Settings → Information**. Runtime updates apply to the frontend and emulator bundle. The System version continues to identify the base image.

## Installing a new System image

For a kernel, boot or System update, back up the card and follow [the image installation steps](install.md).
