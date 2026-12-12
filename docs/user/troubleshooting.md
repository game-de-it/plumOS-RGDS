# Troubleshooting

[日本語](troubleshooting.ja.md) · [Guide index](README.md)

## Card access

- **Missing `PLUMOS` volume** — First boot creates it. Wait for the frontend, choose **START → Shutdown**, then reconnect the card to the computer. Cancel any format prompts.
- **Only large games fail to copy** — The FAT32 `PLUMOS` volume cannot hold a single file of 4 GiB or more. Check [Supported systems](supported-systems.md) for compression formats your system supports.

## Game issues

- **Missing game** — Check the [folder and extension](supported-systems.md). For example, copy `Sample.nes` to `PLUMOS/Roms/nes/`, then run **START → UI Settings → Refresh TOP**.
- **Listed game fails to start** — Highlight it, open **SELECT → CORES** and check the [BIOS requirements](bios.md) for that core. For CD games, [compare the track filenames](storage.md#disc-games-and-multi-disc-sets) with every `FILE` line in the `.cue`.
- **Azahar opens instead of Pocket Native** — Choose `SA: POCKET-NATIVE` under **SELECT → CORES**. Check that the decrypted ROM and the [`title.so` built from it](3ds.md) are together in a folder for that game.
- **Missing save** — Select the same emulator and version used to save and check [save locations](storage.md#saves-and-backups). Keep existing data and settings intact.

## Updates and boot

- **Update rejected** — Check that [all three update files](updates.md) came from the same ZIP and are directly inside `PLUMOS/Updates/`. The current runtime cannot be reapplied.
- **Frontend fails to start** — Preserve the card containing your saves. Check `PLUMOS/Logs/plumOS-RGDS-boot.log` if available. Try [verifying and writing the image](install.md) to a spare card.
