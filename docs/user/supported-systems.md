# Supported systems

[日本語](supported-systems.ja.md) · [Guide index](README.md)

The v0.1.0 frontend (FE) lists 100 systems including MAME 2010.

- **ROM folders** start at the `PLUMOS` volume. Pick one location per system, for example `PLUMOS/Roms/nes/Sample.nes`.
- **Extensions** determine which files appear in the FE. Each emulator has its own format support. [Pocket Native for 3DS](3ds.md) uses a decrypted `.cci` or `.3ds` and the `title.so` built from that ROM, together in a folder for that game.
- **Default** identifies the emulator (core) used initially. RA means RetroArch, PICO means PicoArch and SA means standalone. Highlight a game and use **SELECT → CORES** to choose an alternative.
- The code under the system name is its ID for [shader settings](operation.md#retroarch-display-and-shaders) and other configuration. For Mega Drive, use `megadrive.txt` even if you store ROMs in `Roms/MD/`.

[Games and saves](storage.md) · [BIOS filenames](bios.md)

## Home consoles

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| NES<br>`nes` | `Roms/FC/`<br>`Roms/nes/`<br>`Roms/famicom/` | `.nes`, `.unf`, `.unif`, `.zip`, `.7z` | RA `quicknes` | RA `fceumm`, `nestopia`<br>PICO `quicknes`, `fceumm`, `nestopia` |
| FDS<br>`fds` | `Roms/FDS/`<br>`Roms/FC/`<br>`Roms/fds/`<br>`Roms/_etc/fds/` | `.fds`, `.zip`, `.7z` | RA `fceumm` | RA `nestopia`<br>PICO `fceumm`, `nestopia` |
| SFC<br>`sfc` | `Roms/SFC/`<br>`Roms/sfc/`<br>`Roms/snes/` | `.sfc`, `.smc`, `.fig`, `.bs`, `.swc`, `.zip`, `.7z` | RA `snes9x2005` | RA `snes9x`, `chimerasnes`, `mednafen_supafaust`, `snes9x2002`, `snes9x2005_plus`, `snes9x2010`<br>PICO `snes9x2005`, `snes9x`, `chimerasnes`, `mednafen_supafaust`, `snes9x2002`, `snes9x2005_plus`, `snes9x2010` |
| Mega Drive<br>`megadrive` | `Roms/MD/`<br>`Roms/megadrive/`<br>`Roms/genesis/` | `.gen`, `.md`, `.smd`, `.bin`, `.zip`, `.7z` | RA `genesis_plus_gx` | RA `picodrive`<br>PICO `genesis_plus_gx`, `picodrive` |
| Master System<br>`mastersystem` | `Roms/MS/`<br>`Roms/MD/`<br>`Roms/mastersystem/` | `.sms`, `.bin`, `.zip`, `.7z` | RA `genesis_plus_gx` | RA `picodrive`, `gearsystem`<br>PICO `genesis_plus_gx`, `picodrive`, `gearsystem` |
| 32X<br>`sega32x` | `Roms/THIRTYTWOX/`<br>`Roms/MD/`<br>`Roms/sega32x/`<br>`Roms/_etc/sega32x/` | `.32x`, `.bin`, `.zip`, `.7z` | RA `picodrive` | PICO `picodrive` |
| Sega CD<br>`segacd` | `Roms/SEGACD/`<br>`Roms/segacd/`<br>`Roms/megacd/`<br>`Roms/_etc/segacd/` | `.cue`, `.chd`, `.iso`, `.m3u`, `.bin` | RA `genesis_plus_gx` | RA `picodrive`<br>PICO `genesis_plus_gx`, `picodrive` |
| PC Engine<br>`pcengine` | `Roms/PCE/`<br>`Roms/pcengine/`<br>`Roms/tg16/` | `.pce`, `.sgx`, `.zip`, `.7z` | RA `mednafen_pce_fast` | RA `mednafen_pce`, `mednafen_supergrafx`<br>PICO `mednafen_pce_fast`, `mednafen_supergrafx` |
| SuperGrafx<br>`supergrafx` | `Roms/SGX/`<br>`Roms/PCE/`<br>`Roms/supergrafx/`<br>`Roms/_etc/supergrafx/` | `.sgx`, `.pce`, `.zip`, `.7z` | RA `mednafen_supergrafx` | RA `mednafen_pce_fast`<br>PICO `mednafen_supergrafx`, `mednafen_pce_fast` |
| PC Engine CD<br>`pcenginecd` | `Roms/PCECD/`<br>`Roms/pcenginecd/`<br>`Roms/tg16cd/` | `.cue`, `.ccd`, `.chd`, `.toc`, `.iso`, `.m3u` | RA `mednafen_pce_fast` | PICO `mednafen_pce_fast` |
| PlayStation<br>`psx` | `Roms/PS/`<br>`Roms/PSX/`<br>`Roms/psx/` | `.cue`, `.chd`, `.pbp`, `.m3u`, `.iso`, `.img`, `.bin`, `.mdf`, `.toc`, `.cbn`, `.ccd` | RA `pcsx_rearmed` | SA `pcsx_rearmed`<br>RA `km_duckswanstation_xtreme_amped`, `swanstation_malisx2` |
| N64<br>`n64` | `Roms/N64/`<br>`Roms/n64/` | `.z64`, `.n64`, `.v64`, `.zip`, `.7z` | RA `parallel_n64` | RA `mupen64plus_next`, `mupen64plus_next_malisx2`, `parallel_n64_gles`, `parallel_n64_malisx2`, `ares_n64`<br>SA `mupen64plus-gliden64` |
| Dreamcast<br>`dreamcast` | `Roms/DC/`<br>`Roms/dreamcast/` | `.chd`, `.cdi`, `.gdi`, `.m3u`, `.cue` | RA `flycast_xtreme` | RA `flycast`, `flycast_malisx2`, `flycast2021`, `flycast2021_malisx2` |
| Saturn<br>`saturn` | `Roms/SATURN/`<br>`Roms/saturn/` | `.ccd`, `.cue`, `.chd`, `.iso`, `.m3u`, `.bin` | SA `yabasanshiro-pirry` | SA `yabasanshiro`<br>RA `yabasanshiro`, `beetle_saturn` |
| Neo Geo CD<br>`neogeocd` | `Roms/NEOCD/`<br>`Roms/neogeocd/`<br>`Roms/_etc/neogeocd/` | `.cue`, `.chd` | RA `neocd` | — |
| Atari 2600<br>`atari2600` | `Roms/ATARI2600/`<br>`Roms/atari2600/`<br>`Roms/ATARI/2600/` | `.a26`, `.bin`, `.zip`, `.7z` | RA `stella2014` | — |
| Atari 7800<br>`atari7800` | `Roms/ATARI7800/`<br>`Roms/atari7800/`<br>`Roms/ATARI/7800/` | `.a78`, `.bin`, `.cdf`, `.zip`, `.7z` | RA `prosystem` | — |
| Vectrex<br>`vectrex` | `Roms/VECTREX/`<br>`Roms/vectrex/` | `.vec`, `.bin`, `.zip`, `.7z` | RA `vecx` | — |
| Odyssey2<br>`odyssey2` | `Roms/ODYSSEY2/`<br>`Roms/VIDEOPAC/`<br>`Roms/odyssey2/`<br>`Roms/_etc/odyssey2/` | `.bin`, `.zip`, `.7z` | RA `o2em` | — |
| 3DO<br>`3do` | `Roms/PANASONIC/`<br>`Roms/3do/`<br>`Roms/_etc/3do/` | `.iso`, `.chd`, `.bin`, `.cue` | RA `opera` | — |
| Atari 5200<br>`atari5200` | `Roms/FIFTYTWOHUNDRED/`<br>`Roms/atari5200/`<br>`Roms/ATARI/5200/` | `.a52`, `.bin`, `.rom`, `.xfd`, `.atr`, `.atx`, `.cas`, `.car`, `.xex`, `.zip`, `.7z` | RA `a5200` | RA `atari800` |
| Fairchild Channel F<br>`channelf` | `Roms/FAIRCHILD/`<br>`Roms/channelf/`<br>`Roms/_etc/channelf/` | `.bin`, `.chf`, `.rom`, `.zip`, `.7z` | RA `freechaf` | — |
| ColecoVision<br>`colecovision` | `Roms/colecovision/`<br>`Roms/COLECO/`<br>`Roms/coleco/`<br>`Roms/_etc/coleco/`<br>`Roms/_etc/colecovision/` | `.rom`, `.ri`, `.mx1`, `.mx2`, `.col`, `.dsk`, `.cas`, `.sg`, `.sc`, `.m3u`, `.zip`, `.7z` | RA `bluemsx` | — |
| Intellivision<br>`intellivision` | `Roms/INTELLIVISION/`<br>`Roms/intellivision/`<br>`Roms/_etc/intellivision/` | `.int`, `.bin`, `.rom`, `.zip`, `.7z` | RA `freeintv` | — |
| Atari Jaguar<br>`jaguar` | `Roms/JAGUAR/`<br>`Roms/atarijaguar/`<br>`Roms/ATARI/Jaguar/` | `.j64`, `.jag`, `.rom`, `.abs`, `.cof`, `.bin`, `.prg` | RA `virtualjaguar` | — |
| PC-FX<br>`pcfx` | `Roms/PCFX/`<br>`Roms/pcfx/`<br>`Roms/_etc/pcfx/` | `.cue`, `.ccd`, `.toc`, `.chd`, `.zip`, `.bin` | RA `mednafen_pcfx` | — |
| SG-1000<br>`sg1000` | `Roms/sg1000/`<br>`Roms/SEGASGONE/`<br>`Roms/sg-1000/` | `.sg`, `.mv`, `.bin`, `.rom`, `.sms`, `.gg`, `.zip`, `.7z` | RA `gearsystem` | RA `bluemsx`, `genesis_plus_gx`, `picodrive` |
| Uzebox<br>`uzebox` | `Roms/UZEBOX/`<br>`Roms/uzebox/`<br>`Roms/_etc/uzebox/` | `.uze` | RA `uzem` | — |
| Arduboy<br>`arduboy` | `Roms/ARDUBOY/`<br>`Roms/arduboy/` | `.hex` | RA `arduous` | — |
| Mega Duck<br>`megaduck` | `Roms/MEGADUCK/`<br>`Roms/megaduck/` | `.bin`, `.duck`, `.zip`, `.7z` | RA `sameduck` | — |
| PlayStation 2<br>`ps2` | `Roms/ps2/` | `.iso`, `.bin`, `.img`, `.mdf`, `.gz`, `.cso`, `.zso`, `.chd`, `.elf` | SA `armsx2` | — |

### PlayStation

For multi-disc games, see the [playlist example](storage.md#disc-games-and-multi-disc-sets). For PS2, copy your game (e.g. `Game.iso`) to `PLUMOS/Roms/ps2/` and your console BIOS dump to `PLUMOS/BIOS/ps2/`.

For games that support an analog controller in standalone PCSX-ReARMed, open `Controls → Port 1 device` in the RG menu and select `Analog (SCPH-1150)`.

### N64

If graphics are corrupted, highlight the game, press **SELECT → CORES**, switch from `parallel_n64` to another option such as `mupen64plus_next` and launch the game again. Keep each core’s save states with that core.

In standalone Mupen64Plus, the left stick controls the N64 analog stick and the right stick controls the C buttons.

### Saturn

For games that support the Saturn 3D Control Pad, enable `Analog mode` in the controller settings of standalone YabaSanshiro or Pirry to use the left stick.

## Handheld consoles

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| GB<br>`gb` | `Roms/GB/`<br>`Roms/gb/` | `.gb`, `.zip`, `.7z` | RA `gambatte` | RA `mgba`, `gearboy`, `tgbdual`, `vbam`<br>PICO `gambatte`, `gearboy`, `vbam` |
| GBC<br>`gbc` | `Roms/GBC/`<br>`Roms/GB/`<br>`Roms/gbc/` | `.gbc`, `.zip`, `.7z` | RA `gambatte` | RA `mgba`, `gearboy`, `tgbdual`, `vbam`<br>PICO `gambatte`, `gearboy`, `vbam` |
| GBA<br>`gba` | `Roms/GBA/`<br>`Roms/gba/` | `.gba`, `.zip`, `.7z` | RA `gpsp` | RA `mgba`, `mednafen_gba`, `meteor`, `vba_next`<br>PICO `gpsp`, `mgba` |
| Game Gear<br>`gamegear` | `Roms/GG/`<br>`Roms/GameGear/`<br>`Roms/MD/`<br>`Roms/gamegear/` | `.gg`, `.zip`, `.7z` | RA `genesis_plus_gx` | RA `picodrive`, `gearsystem`<br>PICO `genesis_plus_gx`, `picodrive`, `gearsystem` |
| PSP<br>`psp` | `Roms/PSP/`<br>`Roms/PPSSPP/`<br>`Roms/psp/` | `.iso`, `.cso`, `.chd`, `.pbp` | SA `PPSSPP 2.0 MaliSX2` | SA `PPSSPP 2.0 OpenGL ES`<br>SA `PPSSPP 1.20.4 MaliSX2`<br>SA `PPSSPP 1.20.4 OpenGL ES` |
| Nintendo DS<br>`nds` | `Roms/NDS/`<br>`Roms/nds/` | `.nds` | SA `dsperate-malisx2` | SA `drastic`, `drastic64`, `dsperate`<br>RA `melonds` |
| Nintendo 3DS<br>`3ds` | `Roms/3ds/`<br>`Roms/n3ds/` | `.3ds`, `.3dsx`, `.app`, `.axf`, `.bcci`, `.bcxi`, `.cci`, `.cxi`, `.elf`, `.z3dsx`, `.zcci`, `.zcxi` | SA `pocket-native` | RA `azahar_malisx2`<br>SA `azahar` |
| NGP<br>`ngp` | `Roms/NGP/`<br>`Roms/ngp/` | `.ngp`, `.zip`, `.7z` | RA `mednafen_ngp` | — |
| NGPC<br>`ngpc` | `Roms/NGPC/`<br>`Roms/NGP/`<br>`Roms/ngpc/` | `.ngc`, `.ngpc`, `.zip`, `.7z` | RA `mednafen_ngp` | — |
| WonderSwan<br>`wonderswan` | `Roms/WS/`<br>`Roms/WSC/`<br>`Roms/wonderswan/` | `.ws`, `.zip`, `.7z` | RA `mednafen_wswan` | — |
| WonderSwan Color<br>`wonderswancolor` | `Roms/WSC/`<br>`Roms/wonderswancolor/` | `.wsc`, `.zip`, `.7z` | RA `mednafen_wswan` | — |
| Atari Lynx<br>`lynx` | `Roms/LYNX/`<br>`Roms/lynx/`<br>`Roms/ATARI/Lynx/` | `.lnx`, `.lyx`, `.bll`, `.o`, `.zip`, `.7z` | RA `mednafen_lynx` | RA `handy` |
| Virtual Boy<br>`virtualboy` | `Roms/VB/`<br>`Roms/virtualboy/`<br>`Roms/_etc/viretualboy/` | `.vb`, `.vboy`, `.bin`, `.zip`, `.7z` | RA `mednafen_vb` | — |
| Supervision<br>`supervision` | `Roms/SUPERVISION/`<br>`Roms/supervision/`<br>`Roms/_etc/supervision/` | `.sv`, `.bin`, `.zip`, `.7z` | RA `potator` | — |
| Game & Watch<br>`gameandwatch` | `Roms/GW/`<br>`Roms/GAMEANDWATCH/`<br>`Roms/gameandwatch/`<br>`Roms/_etc/gameandwatch/` | `.mgw`, `.zip`, `.7z` | RA `gw` | — |
| Pokemon Mini<br>`pokemini` | `Roms/POKEMINI/`<br>`Roms/pokemini/`<br>`Roms/_etc/pokemini/` | `.min`, `.zip`, `.7z` | RA `pokemini` | — |
| Palm OS<br>`palm` | `Roms/PALM/`<br>`Roms/palm/` | `.prc`, `.pqa`, `.img`, `.pdb`, `.zip` | RA `mu` | — |
| Dreamcast VMU<br>`vmu` | `Roms/VMU/`<br>`Roms/vmu/`<br>`Roms/_etc/vmu/` | `.vms`, `.dci`, `.bin` | RA `vemulator` | — |

## Arcade

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| Neo Geo<br>`neogeo` | `Roms/NEOGEO/`<br>`Roms/neogeo/`<br>`Roms/_etc/neogeo/` | `.zip`, `.7z` | RA `fbneo` | RA `fbalpha2012`, `fbalpha2012_neogeo` |
| Arcade<br>`arcade` | `Roms/ARCADE/`<br>`Roms/arcade/`<br>`Roms/ATARI/Arcade/` | `.zip`, `.7z` | RA `mame2003_plus` | RA `km_mame2003_xtreme`, `fbneo`, `fbalpha2012`, `mame2000`, `mba_mini`, `mame2010` |
| FBNeo<br>`fbneo` | `Roms/FBNEO/`<br>`Roms/ARCADE/`<br>`Roms/fbneo/` | `.zip`, `.7z` | RA `fbneo` | — |
| MAME 2003+<br>`mame2003plus` | `Roms/MAME2003PLUS/`<br>`Roms/ARCADE/`<br>`Roms/mame/` | `.zip`, `.7z` | RA `mame2003_plus` | — |
| MAME 2010<br>`mame2010` | `Roms/mame2010/` | `.zip` | RA `mame2010` | — |
| CPS1<br>`cps1` | `Roms/CPS1/`<br>`Roms/ARCADE/`<br>`Roms/cps1/` | `.zip`, `.7z` | RA `fbneo` | RA `fbalpha2012`, `fbalpha2012_cps1` |
| CPS2<br>`cps2` | `Roms/CPS2/`<br>`Roms/ARCADE/`<br>`Roms/cps2/` | `.zip`, `.7z` | RA `fbneo` | RA `fbalpha2012`, `fbalpha2012_cps2` |
| CPS3<br>`cps3` | `Roms/CPS3/`<br>`Roms/ARCADE/`<br>`Roms/cps3/` | `.zip`, `.7z` | RA `fbneo` | RA `fbalpha2012`, `fbalpha2012_cps3` |

### MAME 2010

The v0.1.0 image adds a separate **MAME 2010** tile to the frontend. All of the folders below are on the same `PLUMOS` volume.

| ROM location | Frontend entry | What launches |
| --- | --- | --- |
| `Roms/mame2010/` | **MAME 2010** | MAME 2010 is selected by default. This entry scans this folder for ZIPs. |
| `Roms/MAME2003PLUS/` | **MAME 2003+** | MAME 2003+ is selected by default. |
| `Roms/arcade/` | **Arcade** | Defaults to MAME 2003+. Highlight a compatible ZIP and press **SELECT** to choose **RA: MAME2010**. |

MAME 2010 uses the MAME 0.139 ROM set. Keep ZIP filenames and keep any required parent sets or BIOS ZIPs alongside the games. The same ZIP name can exist in different sets with different contents. [MAME 2010 core documentation](https://docs.libretro.com/library/mame_2010/)

## Computers

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| DOS<br>`dos` | `Roms/DOS/`<br>`Roms/pc/` | `.dosz`, `.conf`, `.exe`, `.bat`, `.com`, `.zip` | RA `dosbox_pure` | RA `dosbox_pure_0.9.7` |
| MSX<br>`msx` | `Roms/MSX/`<br>`Roms/msx/`<br>`Roms/msx2/` | `.rom`, `.mx1`, `.mx2`, `.dsk`, `.cas`, `.m3u`, `.zip`, `.7z` | RA `fmsx` | RA `bluemsx` |
| PC-88<br>`pc88` | `Roms/PC88/`<br>`Roms/pc-8800/` | `.d88`, `.u88`, `.m3u`, `.zip` | RA `quasi88` | — |
| PC-98<br>`pc98` | `Roms/PC98/`<br>`Roms/pc-9800/`<br>`Roms/_etc/pc-9800/` | `.d88`, `.d98`, `.fdi`, `.hdi`, `.fdd`, `.2hd`, `.tfd`, `.hdm`, `.xdf`, `.dup`, `.nhd`, `.hdd`, `.thd`, `.hdn`, `.cmd`, `.m3u`, `.zip` | RA `np2kai` | RA `nekop2` |
| X68000<br>`x68000` | `Roms/X68000/`<br>`Roms/x68000/` | `.dim`, `.img`, `.d88`, `.hdm`, `.dup`, `.2hd`, `.hdf`, `.xdf`, `.cmd`, `.m3u`, `.zip`, `.7z` | RA `px68k` | — |
| Amiga<br>`amiga` | `Roms/AMIGA/`<br>`Roms/amiga/`<br>`Roms/_etc/amiga/` | `.adf`, `.adz`, `.dms`, `.fdi`, `.ipf`, `.hdf`, `.hdz`, `.lha`, `.slave`, `.info`, `.cue`, `.ccd`, `.nrg`, `.mds`, `.iso`, `.chd`, `.uae`, `.m3u`, `.zip`, `.7z`, `.rp9` | RA `puae` | RA `puae2021`, `uae4arm`, `km_puae_xtreme_amped` |
| Atari 8-bit<br>`atari800` | `Roms/EIGHTHUNDRED/`<br>`Roms/atari800/`<br>`Roms/ATARI/800/` | `.atr`, `.xfd`, `.dcm`, `.cas`, `.bin`, `.a52`, `.atx`, `.car`, `.rom`, `.com`, `.xex`, `.m3u`, `.zip`, `.7z` | RA `atari800` | — |
| Atari ST<br>`atarist` | `Roms/ATARIST/`<br>`Roms/atarist/`<br>`Roms/_etc/atarist/` | `.st`, `.msa`, `.zip`, `.stx`, `.dim`, `.ipf`, `.vhd`, `.gem`, `.ide`, `.m3u`, `.7z` | RA `hatari` | — |
| Elektronika BK<br>`bk` | `Roms/BK/`<br>`Roms/bk/` | `.bin` | RA `bk` | — |
| Commodore 64<br>`c64` | `Roms/COMMODORE/`<br>`Roms/c64/`<br>`Roms/_etc/c64/` | `.d64`, `.d71`, `.d80`, `.d81`, `.d82`, `.g64`, `.g41`, `.x64`, `.t64`, `.tap`, `.prg`, `.p00`, `.crt`, `.bin`, `.zip`, `.gz`, `.m3u`, `.d6z`, `.d7z`, `.d8z`, `.g6z`, `.g4z`, `.x6z`, `.cmd`, `.vsf`, `.nib`, `.nbz` | RA `vice_x64` | RA `frodo` |
| Amstrad CPC<br>`cpc` | `Roms/CPC/`<br>`Roms/amstradcpc/`<br>`Roms/_etc/amstradcpc/` | `.dsk`, `.sna`, `.zip`, `.tap`, `.cdt`, `.voc`, `.cpr`, `.m3u`, `.kcr`, `.7z` | RA `crocods` | RA `cap32` |
| Sharp X1<br>`sharpx1` | `Roms/sharpx1/`<br>`Roms/XONE/`<br>`Roms/x1/` | `.dx1`, `.zip`, `.2d`, `.2hd`, `.tfd`, `.d88`, `.88d`, `.hdm`, `.xdf`, `.dup`, `.tap`, `.cmd`, `.7z` | RA `x1` | — |
| Thomson MO/TO<br>`thomson` | `Roms/THOMSON/`<br>`Roms/moto/`<br>`Roms/_etc/moto/` | `.fd`, `.sap`, `.k7`, `.m7`, `.m5`, `.rom` | RA `theodore` | — |
| Commodore VIC-20<br>`vic20` | `Roms/VIC20/`<br>`Roms/vic20/`<br>`Roms/_etc/vic20/` | `.d64`, `.d6z`, `.d71`, `.d7z`, `.d80`, `.d81`, `.d82`, `.d8z`, `.g64`, `.g6z`, `.g41`, `.g4z`, `.x64`, `.x6z`, `.nib`, `.nbz`, `.d2m`, `.d4m`, `.t64`, `.tap`, `.tcrt`, `.prg`, `.p00`, `.crt`, `.bin`, `.cmd`, `.m3u`, `.vfl`, `.vsf`, `.zip`, `.7z`, `.gz`, `.20`, `.40`, `.60`, `.a0`, `.b0`, `.rom` | RA `vice_xvic` | — |
| ZX-81<br>`zx81` | `Roms/ZXEIGHTYONE/`<br>`Roms/zx81/` | `.p`, `.tzx`, `.t81`, `.zip`, `.7z` | RA `81` | — |
| ZX Spectrum<br>`zxspectrum` | `Roms/ZXS/`<br>`Roms/zxspectrum/`<br>`Roms/_etc/zxspectrum/` | `.tzx`, `.tap`, `.z80`, `.rzx`, `.scl`, `.trd`, `.dsk`, `.dck`, `.sna`, `.szx`, `.zip`, `.gz`, `.udi`, `.mgt`, `.img`, `.7z` | RA `fuse` | — |

## Game engines

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| EasyRPG<br>`easyrpg` | `Roms/EASYRPG/`<br>`Roms/easyrpg/`<br>`Roms/_etc/EASYRPG/` | `.easyrpg`, `.ldb`, `.zip` | RA `easyrpg` | — |
| PICO-8<br>`pico8` | `Roms/PICO8/`<br>`Roms/PICO/`<br>`Roms/pico-8/` | `.p8`, `.png` | RA `fake08` | RA `retro8` |
| ScummVM<br>`scummvm` | `Roms/SCUMMVM/`<br>`Roms/scummvm/` | `.scummvm`, `.svm` | RA `scummvm` | — |
| OpenBOR<br>`openbor` | `Roms/OPENBOR/`<br>`Roms/openbor/` | `.pak` | SA `openbor` | — |
| TIC-80<br>`tic80` | `Roms/tic80/`<br>`Roms/TIC/`<br>`Roms/tic-80/` | `.tic` | RA `tic80` | — |
| Doom<br>`doom` | `Roms/DOOM/`<br>`Roms/doom/`<br>`Roms/_etc/doom/` | `.wad`, `.iwad`, `.pwad`, `.zip` | RA `prboom` | — |
| Cannonball<br>`cannonball` | `Roms/CANNONBALL/`<br>`Roms/cannonball/`<br>`Roms/_etc/cannonball/` | `.game`, `.88` | RA `cannonball` | — |
| Cave Story<br>`cavestory` | `Roms/CAVESTORY/`<br>`Roms/cavestory/`<br>`Roms/_etc/cavestory/` | `.exe` | RA `nxengine` | — |
| ChaiLove<br>`chailove` | `Roms/CHAILOVE/`<br>`Roms/chailove/`<br>`Roms/_etc/chailove/` | `.chai`, `.chailove` | RA `chailove` | — |
| Daphne<br>`daphne` | `Roms/DAPHNE/`<br>`Roms/daphne/` | `.zip` | RA `daphne` | — |
| Dinothawr<br>`dinothawr` | `Roms/DINOTHAWR/`<br>`Roms/dinothawr/`<br>`Roms/_etc/dinothawr/` | `.game` | RA `dinothawr` | — |
| Flashback<br>`flashback` | `Roms/FLASHBACK/`<br>`Roms/flashback/` | `.map`, `.aba`, `.seq`, `.lev` | RA `reminiscence` | — |
| LowRes NX<br>`lowresnx` | `Roms/LOWRESNX/`<br>`Roms/lowresnx/`<br>`Roms/_etc/lowresnx/` | `.nx` | RA `lowresnx` | — |
| Lutro<br>`lutro` | `Roms/LUTRO/`<br>`Roms/lutro/`<br>`Roms/_etc/lutro/` | `.lutro`, `.love`, `.lua` | RA `lutro` | — |
| MicroW8<br>`microw8` | `Roms/MICROW8/`<br>`Roms/microw8/`<br>`Roms/_etc/microw8/` | `.uw8`, `.wasm` | RA `uw8` | — |
| Mr.Boom<br>`mrboom` | `Roms/MRBOOM/`<br>`Roms/mrboom/` | `.desktop` | RA `mrboom` | — |
| Quake<br>`quake` | `Roms/QUAKE/`<br>`Roms/quake/`<br>`Roms/_etc/quake/` | `.pak` | RA `tyrquake` | — |
| Rick Dangerous<br>`rickdangerous` | `Roms/rickdangerous/`<br>`Roms/XRICK/`<br>`Roms/xrick/` | `.zip` | RA `xrick` | — |
| Wolfenstein 3D<br>`wolf3d` | `Roms/WOLF3D/`<br>`Roms/wolf3d/` | `.wl6`, `.n3d`, `.sod`, `.sdm`, `.wl1`, `.pk3`, `.exe` | RA `ecwolf` | — |
| PuzzleScript<br>`puzzlescript` | `Roms/PUZZLESCRIPT/`<br>`Roms/puzzlescript/` | `.pz`, `.pzp` | RA `puzzlescript` | — |
| Super Bros War<br>`superbroswar` | `Roms/SUPERBROSWAR/`<br>`Roms/superbroswar/` | `.game` | RA `km_superbroswar` | — |

## Apps and other systems

| System | ROM folders | Recognized extensions | Default launcher | Alternatives |
| --- | --- | --- | --- | --- |
| Ports<br>`ports` | `Roms/PORTS/`<br>`Roms/A30PORTS/`<br>`Roms/ports/` | `.sh` | external `port` | — |
| Pyxel<br>`pyxel` | `Roms/pyxel/`<br>`Roms/PYXEL/` | `.pyxapp`, `.py` | pyxel `rgds` | — |
| 2048<br>`2048` | `Roms/2048/` | — | RA `2048` | — |
| Java ME<br>`j2me` | `Roms/J2ME/`<br>`Roms/j2me/`<br>`Roms/_etc/j2me/` | `.jar`, `.sqc`, `.jam`, `.jad`, `.kjx`, `.adf`, `.sec`, `.sto`, `.sp`, `.sp0`, `.sp1`, `.sp2`, `.sp3`, `.sp4`, `.sp5`, `.sp6`, `.sp7`, `.sp8`, `.sp9` | RA `freej2me_plus` | — |
| Game Music Emu<br>`music` | `Roms/MUSIC/`<br>`Roms/music/`<br>`Roms/_etc/music/` | `.ay`, `.gbs`, `.gym`, `.hes`, `.kss`, `.nsf`, `.nsfe`, `.sap`, `.spc`, `.vgm`, `.vgz`, `.zip` | RA `gme` | — |
| TI-83<br>`ti83` | `Roms/TI83/`<br>`Roms/ti83/`<br>`Roms/_etc/ti83/` | `.8xp`, `.8xk`, `.8xg` | RA `numero` | — |
