<p align="center">
  <img src="docs/images/plumos-logo.png" width="320" alt="plumOS">
</p>

<p align="center">
  <img src="docs/images/rg-ds.jpg" width="760" alt="Anbernic RG DS running plumOS with the graphic frontend above and the control panel below">
</p>

| Text mode | Graphic mode | Gallery mode |
| :---: | :---: | :---: |
| <img src="docs/images/frontend-text.png" width="248" alt="Text mode on the RG DS"> | <img src="docs/images/frontend-graphic.png" width="248" alt="Graphic mode on the RG DS"> | <img src="docs/images/frontend-gallery.png" width="248" alt="NES gallery on the RG DS with Argus selected"> |

# plumOS-RGDS

[日本語](README.ja.md)

plumOS-RGDS is SD-boot Linux firmware for the **Anbernic RG DS**. It brings the plumOS frontend, RetroArch, PicoArch and standalone emulators to both displays. Use the upper touchscreen for PPSSPP 2.0 menus and the lower one for DS and 3DS touch controls.

| Documentation | English | 日本語 |
| --- | --- | --- |
| Documentation index | [All guides](docs/README.md) | [ドキュメント目次](docs/README.ja.md) |
| User guide | [Install, play, and update](docs/user/README.md) | [インストール・遊び方・更新](docs/user/README.ja.md) |
| Developer guide | [Architecture, build, and release testing](docs/developer/README.md) | [構成・ビルド・リリース試験](docs/developer/README.ja.md) |

Start with a spare microSD card. [Install v0.1.0](docs/user/install.md), [add your games](docs/user/storage.md), then [learn the controls](docs/user/operation.md). Supply your own game dumps.

The v0.1.1 runtime in the [device test record (Japanese)](docs/boot-test.ja.md) was for update testing. Use the v0.1.0 image for the initial release.

## License

Original plumOS-RGDS code and documentation are available under the [MIT License](LICENSE). Emulators, cores, firmware, assets and other third-party components in the image retain their respective licenses. See [Third-party notices](THIRD_PARTY_NOTICES.md).
