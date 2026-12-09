# Playing Nintendo 3DS on the RG DS

[日本語](../3ds-play.ja.md) · [User guide](README.md)

Pocket Native is the plumOS default for Nintendo 3DS. To use it, prepare a decrypted `.cci` or `.3ds` dump from your cartridge and a Pocket Native AArch64 `title.so` converted from that same dump. The RG DS loads and executes this file, so use a build you trust. Keep the pair in its own folder on the `PLUMOS` volume.

```text
PLUMOS/Roms/3ds/Game Name/
├── Game.cci
└── title.so
```

Open **Nintendo 3DS** in the frontend, choose the folder, and press **A** on the ROM entry. The release image uses the `title.so` beside the ROM. With Pocket Native selected and no matching converted file available, a regular ROM starts in standalone Azahar. The **SELECT** menu shows the emulator selection. When you explicitly select Azahar, choose the ROM entry to launch it with Azahar.

Pocket Native runs at native 3DS resolution and uses the RG DS's two physical screens at 60 Hz. Tap the lower screen for touch input. Press **RG** for the menu, use **Display → Show fps** for the counter, and press **SELECT + START** to exit.

Game saves go under `PLUMOS/Saves/pocket-native/<title-id>/user/`. Azahar uses its own save location. Shader compilation can briefly interrupt drawing or audio on the first visit to a scene. The RG DS reuses the generated cache from `PLUMOS/Saves/pocket-native/cache-g29p1/`. If you have compatible `shaders.txt` and `shaders.txt.vertex/` records for the same title from another device, place them beside the ROM so Pocket Native can import them and build its local GPU cache.

If your conversion tool generated `vertex/vertex.txt` and companion files, you can also place the `vertex/` folder beside the ROM for shader preloading.
