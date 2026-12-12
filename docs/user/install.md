# Writing the system card and first boot

[日本語](install.ja.md) · [Guide index](README.md)

## 1. Gather the files and equipment

- A spare microSD card of at least 8 GB and a card reader. One card holds the OS and games. **Writing the image erases the entire target card.** Keep your current card as a backup.
- An SD imaging tool on your computer, such as balenaEtcher.
- The following two files from **v0.1.0 → Assets** on [GitHub Releases](https://github.com/game-de-it/plumOS-RGDS/releases). Save both in the same folder on your computer.

| File | Purpose |
| --- | --- |
| `plumOS-RGDS-v0.1.0.img.gz` | Compressed disk image to write to the card |
| `plumOS-RGDS-v0.1.0.img.gz.sha256` | Checksum for the compressed download. Keep it on your computer. |

The `Source code` archives are for developers. The initial release has no update ZIP.

## 2. Verify the download

### Why check SHA-256 before extracting?

**This check catches incomplete or damaged downloads before you erase the card.** Even a file with the right name can be missing data. A damaged download can fail to extract or write, or leave the RG DS unable to boot.

SHA-256 calculates a 64-character value from the contents of a file. The `.sha256` file contains the value calculated when the release was prepared. If your computer calculates the same value, you can be confident the download matches the release.

**Check `plumOS-RGDS-v0.1.0.img.gz`.** The published value was calculated on the compressed file. Extraction changes the bytes, so a perfectly good `.img` will give a different result. If you already extracted the image and still have the original `.img.gz`, you can verify that original file now.

### Check the file on your computer

Open PowerShell or a terminal in the folder containing both files. Run the command for your OS **before extracting the image**.

| OS | Command |
| --- | --- |
| Windows (PowerShell) | `Get-FileHash .\plumOS-RGDS-v0.1.0.img.gz -Algorithm SHA256` |
| macOS | `shasum -a 256 -c plumOS-RGDS-v0.1.0.img.gz.sha256` |
| Linux | `sha256sum -c plumOS-RGDS-v0.1.0.img.gz.sha256` |

On Windows, open the `.sha256` file in Notepad. Compare its first 64 characters with the `Hash` value, ignoring letter case. On macOS and Linux, look for `OK`.

- **Match** — Continue to the next step. This checks the download on your computer. Use your imaging tool’s verification option, if available, to check the card after writing.
- **Mismatch** — Stop before writing. Check that the `.img.gz` and `.img.gz.sha256` come from the same release. If they still do not match, download both again and repeat the check.
- **File not found** — Check the current folder and filenames. If your browser automatically extracted the download and only the `.img` remains, turn off automatic extraction and download the `.img.gz` again.

## 3. Write and start the card

1. Select the `.img.gz` in your imaging tool. If necessary, extract it and select `plumOS-RGDS-v0.1.0.img`. Check the target card's name and capacity, then write the disk image. A normal file copy cannot create a bootable card.
2. Safely eject the card after writing. **Cancel** any prompts to format partitions.
3. Insert the card with the RG DS powered off and turn it on. First boot creates the `PLUMOS` user volume. Leave the unit powered until the game selection screen (frontend, or FE) appears. An empty game list is normal.
4. Open **START → System Settings → Information** and check for `PLUMOS: 0.1.0`.
5. To use a card reader, choose **START → Shutdown** and wait for power off before removing the card. Open `PLUMOS` on your computer. You can also leave the card inserted and [transfer games over the network or USB](network.md).

Next, [add your first game](storage.md).
