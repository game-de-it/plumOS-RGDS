# Storage, trial runtime and recovery

[日本語](storage-and-updates.ja.md) · [Guide index](README.md)

## Before an update test

Write the candidate image to a spare card, complete first boot, start a test game, save in game and return to the frontend. Run the following over USB ADB to record System and runtime versions and the factory runtime hash. Record SHA-256 values for the test ROM and each [save file](../user/storage.md) too.

```sh
adb shell 'cat /etc/os-release /run/plumos-rgds/emulators/VERSION'
adb shell 'sha256sum /usr/lib/plumos-rgds/emulators.squashfs'
```

## Install and check a signed test build

Copy `plumOS-RGDS-runtime.squashfs`, `plumOS-RGDS-runtime.sha256` and `plumOS-RGDS-runtime.sig` from the same test build into `PLUMOS/Updates/` as described in the [update guide](../user/updates.md). Choose **START → System Settings → System Update**. After the reboot, wait for the frontend and run the following checks.

```sh
adb shell 'cat /etc/os-release /run/plumos-rgds/emulators/VERSION'
adb shell 'sha256sum /storage/plumos-rgds/emulators.squashfs /storage/plumos-rgds/emulators.squashfs.previous'
```

After the first update, expect the original System version and the test runtime version. Compare the first hash with the first 64 characters of the test manifest and the `.previous` hash with the factory hash recorded above. Compare the ROM and save hashes before resuming play, then load the save.

## Recovery

The boot path can fall back to the previous runtime when a staged archive is damaged. If the card cannot boot, use a spare with a verified IMG and preserve the original for save recovery. Use a new IMG to change the kernel, boot assets or System.
