# Writing the system card and first boot

[日本語](install.ja.md) · [Guide index](README.md)

## Prepare the card

Use a spare microSD card of at least 8 GB and a card reader. Back up your existing card before writing any image. The RG DS uses one card for the OS and user data.

## Write and boot

1. Obtain the RG DS image and its SHA-256 manifest from the same release. Verify the file you downloaded with `shasum -a 256 <filename>` on macOS or `sha256sum <filename>` on Linux. Compare the result with the line for that file in the manifest.
2. Write the image to a spare microSD card of at least 8 GB. Use the compressed `.img.gz` if your writer can read it, or extract it and write the `.img`. Verify the target before writing because imaging overwrites the card.
3. Insert the card in the RG DS and turn it on. Wait for setup and the frontend (FE). The first boot creates the `PLUMOS` data volume, which you can open from a computer with a card reader.
4. Shut down the RG DS from the START menu before removing the card.

[Recognizing the PLUMOS volume](storage.md)
