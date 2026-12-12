# BIOS filenames and locations

[日本語](bios.ja.md) · [Guide index](README.md)

A BIOS contains system software from the original console. Check your core in [Supported systems](supported-systems.md) and use BIOS dumps from your own hardware for that core and region. The RetroArch rows list filenames recognized by the cores, including optional files and files for specific modes. You do not need every file in the table.

**Example** — For `BIOS/dc/dc_boot.bin`, open the card’s `PLUMOS` volume, create `dc` inside `BIOS` if needed and copy `dc_boot.bin` into it. Match the capitalization shown. The PS2 entry `BIOS/ps2/` is a folder. ARMSX2 identifies the PS2 BIOS file inside it by its contents.

## Sega Saturn

YabaSanshiro-Pirry uses the first file present in this order.

1. `BIOS/saturn_bios.bin`
2. `BIOS/sega_101.bin`
3. `BIOS/mpr-17933.bin`
4. `BIOS/saturn/mpr-17933.bin`

Beetle Saturn uses `BIOS/sega_101.bin` for Japan and `BIOS/mpr-17933.bin` for North America and Europe.

## Consoles, handhelds and arcade

| System and core | Recognized firmware examples |
| --- | --- |
| FDS · fceumm | `BIOS/disksys.rom` |
| PlayStation · pcsx_rearmed | `BIOS/scph5500.bin`, `BIOS/scph5501.bin`, `BIOS/scph5502.bin`, `BIOS/psxonpsp660.bin` |
| Game Boy / Game Boy Color · gambatte | `BIOS/gb_bios.bin`, `BIOS/gbc_bios.bin` |
| GBA · gpsp | `BIOS/gba_bios.bin` |
| Mega-CD / Sega CD · genesis_plus_gx | `BIOS/bios_CD_E.bin`, `BIOS/bios_CD_U.bin`, `BIOS/bios_CD_J.bin` |
| PC Engine CD · mednafen_pce_fast | `BIOS/syscard3.pce`, `BIOS/syscard2.pce`, `BIOS/syscard1.pce`, `BIOS/gexpress.pce` |
| PC-FX · mednafen_pcfx | `BIOS/pcfx.rom` |
| Dreamcast / NAOMI · flycast | `BIOS/dc/dc_boot.bin`, `BIOS/dc/naomi.zip`, `BIOS/dc/naomi2.zip`, `BIOS/dc/hod2bios.zip`, `BIOS/dc/f355dlx.zip`, `BIOS/dc/f355bios.zip`, `BIOS/dc/airlbios.zip`, `BIOS/dc/awbios.zip` |
| Neo Geo · fbneo | `BIOS/fbneo/neogeo.zip` |
| Neo Geo CD · neocd | `BIOS/neocd/neocd_f.rom`, `BIOS/neocd/neocd_sf.rom`, `BIOS/neocd/front-sp1.bin`, `BIOS/neocd/neocd_t.rom`, `BIOS/neocd/neocd_st.rom`, `BIOS/neocd/top-sp1.bin`, `BIOS/neocd/neocd_z.rom`, `BIOS/neocd/neocd_sz.rom`, `BIOS/neocd/neocd.bin` |
| 3DO · opera | `BIOS/panafz1.bin`, `BIOS/panafz10.bin`, `BIOS/panafz10-norsa.bin`, `BIOS/panafz10e-anvil.bin`, `BIOS/panafz10e-anvil-norsa.bin`, `BIOS/goldstar.bin`, `BIOS/panafz1-kanji.bin`, `BIOS/panafz10ja-anvil-kanji.bin`, `BIOS/panafz1j.bin` |
| Atari Lynx · mednafen_lynx | `BIOS/lynxboot.img` |
| Atari 5200 · a5200 | `BIOS/5200.rom` |
| Odyssey² · o2em | `BIOS/o2rom.bin`, `BIOS/c52.bin`, `BIOS/g7400.bin`, `BIOS/jopac.bin` |
| Intellivision · freeintv | `BIOS/exec.bin`, `BIOS/grom.bin` |
| Channel F · freechaf | `BIOS/sl31253.bin`, `BIOS/sl31254.bin`, `BIOS/sl90025.bin` |
| PlayStation 2 · ARMSX2 | `BIOS/ps2/` |
| Nintendo DS · RetroArch melonDS | `BIOS/bios7.bin`, `BIOS/bios9.bin`, `BIOS/firmware.bin` |

## Computers and other systems

| System and core | Recognized firmware examples |
| --- | --- |
| MSX · fmsx | `BIOS/MSX.ROM`, `BIOS/MSX2.ROM`, `BIOS/MSX2EXT.ROM`, `BIOS/MSX2P.ROM`, `BIOS/MSX2PEXT.ROM`, `BIOS/DISK.ROM`, `BIOS/FMPAC.ROM`, `BIOS/MSXDOS2.ROM`, `BIOS/PAINTER.ROM` |
| PC-88 · quasi88 | `BIOS/quasi88/n88.rom`, `BIOS/quasi88/n88_0.rom`, `BIOS/quasi88/n88_1.rom`, `BIOS/quasi88/n88_2.rom`, `BIOS/quasi88/n88_3.rom`, `BIOS/quasi88/n88n.rom`, `BIOS/quasi88/disk.rom`, `BIOS/quasi88/n88knj1.rom`, `BIOS/quasi88/n88knj2.rom` |
| PC-98 · np2kai | `BIOS/np2kai/font.bmp`, `BIOS/np2kai/FONT.ROM`, `BIOS/np2kai/bios.rom`, `BIOS/np2kai/itf.rom`, `BIOS/np2kai/sound.rom`, `BIOS/np2kai/2608_BD.WAV`, `BIOS/np2kai/2608_SD.WAV`, `BIOS/np2kai/2608_TOP.WAV`, `BIOS/np2kai/2608_HH.WAV` |
| X68000 · px68k | `BIOS/keropi/iplrom.dat`, `BIOS/keropi/cgrom.dat`, `BIOS/keropi/iplrom30.dat` |
| Amiga · puae | `BIOS/kick33180.A500`, `BIOS/kick34005.A500`, `BIOS/kick37175.A500`, `BIOS/kick37350.A600`, `BIOS/kick40063.A600`, `BIOS/kick39106.A1200`, `BIOS/kick40068.A1200`, `BIOS/kick39106.A4000`, `BIOS/kick40068.A4000` |
| Atari ST · hatari | `BIOS/tos.img` |
| Atari 8-bit · atari800 | `BIOS/ATARIBAS.ROM`, `BIOS/ATARIOSA.ROM`, `BIOS/ATARIOSB.ROM`, `BIOS/ATARIXL.ROM` |
| Sharp X1 · x1 | `BIOS/xmil/IPLROM.X1`, `BIOS/xmil/IPLROM.X1T` |
| Elektronika BK · bk | `BIOS/bk/B11M_BOS.ROM`, `BIOS/bk/B11M_EXT.ROM`, `BIOS/bk/BAS11M_0.ROM`, `BIOS/bk/BAS11M_1.ROM`, `BIOS/bk/DISK_327.ROM`, `BIOS/bk/BASIC10.ROM`, `BIOS/bk/FOCAL10.ROM`, `BIOS/bk/MONIT10.ROM` |
| Pokémon Mini · pokemini | `BIOS/bios.min` |
| Palm OS · mu | `BIOS/palmos40-en-m500.rom`, `BIOS/palmos41-en-m515.rom`, `BIOS/palmos52-en-t3.rom`, `BIOS/palmos60-en-t3.rom` |
| Wolfenstein 3D · ECWolf | Place the engine file at `BIOS/ecwolf.pk3` in addition to the game data. [Libretro file information](https://github.com/libretro/libretro-database/blob/master/dat/System.dat) |
| TI-83 · numero | `BIOS/ti83se.rom`, `BIOS/ti83plus.rom`, `BIOS/ti83.rom` |

PPSSPP does not require a PSP BIOS. The DS entries apply to the RetroArch melonDS profile. BlueMSX can use additional BIOS/Machines and BIOS/Databases data.
