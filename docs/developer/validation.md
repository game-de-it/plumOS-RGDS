# Device validation

[日本語](validation.ja.md) · [Guide index](README.md)

When changing a shared plumOS feature, compare the shipped RK3566 menu entries, defaults, controls, authentication and data locations. Record differences arising from RG DS hardware or requested features, and identify which paths were tested on the device. [RG DS and RK3566 comparison (Japanese)](../validation/2026-12-09-rgds-series-parity.md)

Run the host verifier with the exact release candidate and the extracted signed update directory. The verifier uses a disposable copy of the IMG and exercises provisioning, signed runtime activation, rejection cases, and recovery.

```bash
bash scripts/verify-image.sh /path/to/plumOS-RGDS-v0.1.0.img \
  /path/to/Updates
```

Write the same IMG to a spare SD and confirm boot, provisioning, FE and USB ADB on the RG DS. Install the exact signed update from **System Update**. Confirm automatic reboot, active runtime version and hash, previous runtime backup, and preservation of ROMs and saves. For changes to launchers or display and audio paths, test the affected games for controls, menus, both displays where applicable, audio, and return to FE. [Device test record (Japanese)](../boot-test.ja.md)

The original v0.1.0 candidate and its signed v0.1.1 test runtime passed the physical RG DS update. The repacked candidate and its signed package were subsequently verified on an image-backed SD copy. [Boot and update evidence](../boot-test.ja.md) · [Emulator validation](../validation/)
