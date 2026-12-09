# Storage, trial runtime and recovery

[日本語](storage-and-updates.ja.md) · [Guide index](README.md)

## Stage and boot the trial

Use a spare card with the target RG DS image. Start **System Update** with a valid package to stage it for the next boot. [Update steps](../user/updates.md)

## Verify and keep the trial

Use ADB to check `/etc/os-release`, `/run/plumos-rgds/emulators/VERSION`, FE readiness, and the hashes of the active and previous archives. Confirm PLUMOS and representative saves remain accessible.

## Recovery

The boot path can fall back to the previous runtime when a staged archive is damaged. If the card cannot boot, use a spare with a verified IMG and preserve the original for save recovery. Use a new IMG to change the kernel, boot assets or System.
