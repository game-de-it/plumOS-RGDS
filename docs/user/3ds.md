# Playing Nintendo 3DS on the RG DS

[日本語](../3ds-play.ja.md) · [User guide](README.md)

Pocket Native is the default Nintendo 3DS core on plumOS. If you already have a matching `title.so`, skip to [Copy the game to the SD card](#copy-the-game-to-the-sd-card).

## Build a Pocket Native `title.so`

Build this file once per game on your computer. It contains the game's code translated for the RG DS CPU. Keep the original ROM for play. Start with a decrypted `.cci` or `.3ds` dump of your own cartridge in a separate folder for each game. Use the exact dump you will play, including region and revision. The RG DS executes `title.so`, so build it yourself and keep both files private.

[Windows](#windows) · [Mac](#mac)

### Windows

1. Download `pocket-native-kit.exe` from **Assets** on the [Pocket Native v0.6.6 release page](https://github.com/whovian64/pocket-native/releases/tag/v0.6.6). Open it while online so the kit can download its compiler on first use.
2. Click **Add games…** and select one ROM, or drop it onto the window. Leave **Console keys** empty for a decrypted cartridge dump.
3. Check **Build into**. Use **Change…** to select an empty output folder to make the result easy to find.
4. Check **Build games only** and click **Build 1 game**. **Precache shaders** is optional.
5. When the build finishes, click **Open the build folder**. From there, follow this path.

   ```text
   Pocket Native\pocket-native\games\<16-digit title ID>\title.so
   ```

6. Copy that `title.so` beside the original ROM. The RG DS already includes Pocket Native, so you can leave the rest of the kit's output on your PC.

If the build fails, check `pocket-native-kit-log.txt` in the **Build into** folder and see the [Kit troubleshooting guide](https://github.com/whovian64/pocket-native/blob/v0.6.6/START_HERE.md#if-something-goes-wrong).

### Mac

These steps use [Docker Desktop for Mac](https://docs.docker.com/desktop/setup/install/mac-install/) on Apple silicon to build a Linux AArch64 library. Allow several GB of free space for the tools and temporary files in addition to your ROM.

1. Install Docker Desktop, open it, and wait for it to finish starting.
2. Open [build-title-macos.sh](../../scripts/3ds/build-title-macos.sh) on GitHub and click **Download raw file**. Save it in Downloads.
3. Open Terminal. This example uses a file called `Game.cci` in a folder called `MyGame` in Downloads.

   ```bash
   bash "$HOME/Downloads/build-title-macos.sh" "$HOME/Downloads/MyGame/Game.cci"
   ```

   To enter your own path, type `bash "$HOME/Downloads/build-title-macos.sh"` followed by a space, drag the ROM from Finder into Terminal, and press Return.

4. The first run downloads the build tools and Pocket Native v0.6.6 source. Conversion runs with networking disabled and read-only access to the ROM. The `compiled … of …` lines show progress.
5. Look for `AArch64` beside `Machine:` and a final `Created:` line. The new `title.so` is beside the ROM.

If you see `Already exists`, the script stopped to protect an existing `title.so`. Move it to a separate folder before rebuilding.

## Copy the game to the SD card

Copy the folder containing both files to `Roms/3ds` on the `PLUMOS` volume.

```text
PLUMOS/Roms/3ds/Game Name/
├── Game.cci
└── title.so
```

Open **Nintendo 3DS** in the frontend, choose the folder, and press **A** on the ROM entry. The release image uses the `title.so` beside the ROM. With Pocket Native selected and a missing or invalid AArch64 library, a regular ROM starts in standalone Azahar. The **SELECT** menu shows the emulator selection. When you explicitly select Azahar, choose the ROM entry to launch it with Azahar.

Press **RG** in game to check that the Pocket Native menu opens. If Azahar opens instead, check the core selection and folder layout. A successful conversion does not guarantee game compatibility.

Pocket Native runs at native 3DS resolution and uses the RG DS's two physical screens at 60 Hz. Tap the lower screen for touch input. Press **RG** for the menu, use **Display → Show fps** for the counter, and press **SELECT + START** to exit.

Game saves go under `PLUMOS/Saves/pocket-native/<title-id>/user/`. Azahar uses its own save location. Shader compilation can briefly interrupt drawing or audio on the first visit to a scene. The RG DS reuses the generated cache from `PLUMOS/Saves/pocket-native/cache-g29p1/`.

**Optional shader import** — For a first playthrough, the ROM and `title.so` are enough. On another RG DS, look under `PLUMOS/Saves/pocket-native/<title-id>/` on the source card. The title ID is the game’s 16-digit hexadecimal identifier. If you have compatible `shaders.txt` and `shaders.txt.vertex/` records for the same title from another device, place them beside the ROM so Pocket Native can import them and build its local GPU cache.

If your conversion tool generated `vertex/vertex.txt` and companion files, you can also place the `vertex/` folder beside the ROM for shader preloading.
