# OpenSK-KNULLI

Runs [OpenSK-Vita v1.1.1](https://github.com/j-w-i/OpenSK-Vita/releases/tag/v1.1.1), an open source engine for Skyrim (2011) on the PS Vita, on ARM64 Linux handhelds with a Mali GPU. One program and one launcher for all of them. Developed on an Anbernic RG34XX SP with KNULLI, also tested on an Anbernic RG DS with BananaOS.

**Playable, early.** There is no download: you build it, and you convert the data from your own copy of the game. This repository holds no game files, no upstream source and no binaries.

## Where it runs

It needs OpenGL ES 3.1, 1 GB of memory, glibc 2.17 or newer, SDL2 and about 7 GB on the card.

| System | |
|---|---|
| KNULLI | Runs: RG34XX SP (Allwinner H700, Mali-G31, Mali's own driver), 720 × 480 |
| BananaOS | Runs: RG DS (Rockchip RK3568, Mali-G52, Mesa's Panfrost), 640 × 480 on the upper screen. Benchmark only, not played yet |
| muOS | Not tried |
| ROCKNIX | Not tried |
| ArkOS, dArkOS, ArkOS4Clones | Not tried. Their RK3326 is slower than the two chips above |
| NextOS | Not on its boxes with a Mali-450: that has OpenGL ES 2 only |

"Not tried" means just that: the program and the launcher are made for these systems, and what could be checked without them was (old glibc, the launcher's branches, drivers without `GL_EXT_buffer_storage`, Mesa), but nobody has started it there. Reports are welcome.

## How it works

The engine, its Vita renderer and its Vita program are compiled as they are, but for the shape of the picture. This project puts the Vita's graphics library underneath them:

- `gles/gxm_gles.c`: SceGxm on OpenGL ES 3.1, on a thread of its own. Memory blocks are mapped GL buffers, so vertices, indices and uniforms are not copied. For drivers without `GL_EXT_buffer_storage`, and for Panfrost, it notes which pages were written to and copies those. (Panfrost searches the indices of every draw for the lowest and the highest one, in memory that is slow to read. Told the range with `glDrawRangeElements`, it went from 16 to 60 fps.)
- `gles/cg2essl.py`: translates the engine's Cg shaders to GLSL ES when you build.
- `gles/screen.py` and `kes_screen.c`: the Vita's picture is always 16 : 9. These change the few lines of the engine that say so, in copies made when you build: the view gets the screen's shape, 3 : 2 or 4 : 3 or square, menus keep their proportions and their panels reach the edges.
- `gles/kes_hooks.c`: two things the engine does for the Vita's chip. That one shades only what is seen in the end, so solid things came sorted by material; a Mali shades whatever is nearest so far, so they now come in three bands of distance, near ones first, which makes the slowest places 3 to 18 % faster on an RG34XX SP. And the engine leaves out small distant things when there is no time for them: it now counts the pictures the screen had to go without, where it used to take nearly every picture for late, so places with time to spare show everything.
- `gles/kes_*.c`: screen, buttons, sound and the few system calls the program uses, through SDL2. EGL and OpenGL ES are looked up when the program starts, and only old names of glibc are used, so that one file fits every system.
- `gles/include/psp2/`: declarations of just those calls, written for this project. No Vita SDK is needed.
- `tools/osk_etc2.cpp`: rewrites the converted DXT textures as ETC2, which Mali GPUs can sample.

## Speed

The engine's own benchmark routes, with vertical sync, so 60 fps is the most there can be. "Within" is the time that 95 and 99 of 100 frames took at most.

| Route | RG34XX SP, 720 × 480 | within | RG DS, 640 × 480 | within |
|---|---|---|---|---|
| Riverwood, standing | 56 fps | 33.0 / 33.8 ms | 60 fps | 17.1 / 17.3 ms |
| Riverwood, walking | 56 fps | 32.9 / 33.8 ms | 59 fps | 17.1 / 33.4 ms |
| Sleeping Giant Inn | 58 fps | 17.3 / 33.6 ms | 60 fps | 16.9 / 17.0 ms |
| Whiterun, city | 51 fps | 33.5 / 34.3 ms | 47 fps | 33.6 / 34.2 ms |
| Whiterun, plains | 58 fps | 17.7 / 33.6 ms | 60 fps | 16.9 / 16.9 ms |
| Flight from Riverwood to Whiterun | 51 fps | 33.7 / 50.0 ms | 50 fps | 33.5 / 33.8 ms |

Upstream has 64 of these routes: towns, dungeons, Blackreach, storms, dragons, fights. All of them ran to the end on the RG34XX SP, the slowest at 41 fps on average.

The first time a shader is needed it has to be built, and the picture stutters. Those of most places are built ahead in the background, once, at the first start: that takes about two minutes on the RG34XX SP and 40 seconds on the RG DS. After that they are loaded on the title screen and while a place is loaded.

## What was tried

On the RG34XX SP: new game up to the roll call in Helgen, making a character, walking, drawing and swinging a weapon, blocking, the journal, inventory, map, skills and magic menus, saving, loading, music and sound output. Not tried: long sessions, playing through quests and dungeons, the add-ons. What the engine itself does and does not have is described upstream; there is no music on the title screen, for one.

## Build

On Linux or WSL with Bash, CMake 3.20+, Ninja, Python 3 and the GNU AArch64 cross compiler. `SYSROOT` is a folder with `include/{EGL,GLES3,KHR,SDL2}` and any ARM64 `libSDL2.so` in `lib/`.

```bash
git clone --depth 1 --branch v1.1.1 https://github.com/j-w-i/OpenSK-Vita.git engine
bash build_gles.sh engine SYSROOT build            # -> build/opensk
```

Convert the data with upstream's converter ([its instructions](https://github.com/j-w-i/OpenSK-Vita/blob/v1.1.1/docs/INSTALL.md)), then the textures. This changes the files in place, so keep a copy or be ready to convert again; the folder is then for this port only.

```bash
bash tools/build_etc2.sh engine ETCPAK etc2        # ETCPAK: a checkout of github.com/wolfpld/etcpak
etc2/osk-etc2 DATA
```

## Install

In the ports folder of the device:

```
Skyrim Vita.sh          from port/
opensk/opensk           the program
opensk/settings.sh      from port/
opensk/data/            the converted data: *.osk, *.oswz, *.oswf, opensk_manifest.txt, etc2.txt
```

| System | Ports folder |
|---|---|
| KNULLI | `/userdata/roms/ports` |
| ROCKNIX | `/storage/roms/ports` |
| ArkOS and its relatives | `/roms/ports`, or `/roms2/ports` on a second card |
| BananaOS | `roms/ports` on the card |
| muOS | `ROMS/Ports` for `Skyrim Vita.sh`, `ports/opensk` for the folder |

[PortMaster](https://portmaster.games) should be installed, except on KNULLI and BananaOS: the launcher asks it about the buttons and the screen.

The first start writes `opensk/data/quality.txt`, the engine's settings, with the size of the picture: that of the screen, or a smaller one of the same shape on large screens. Fewer pixels are faster: try `m3 res=480x320` on a 3 : 2 screen, `m3 res=480x360` on a 4 : 3 one. Menus, compass and subtitles are drawn as large as the screen has room for, up to a third larger than on a Vita; `KES_UI` in `opensk/settings.sh` sets another size. The same file has the switches for the buttons, a second or upright screen, and drivers that make trouble. `opensk/log.txt` tells what happened.

| Button | |
|---|---|
| A, B, X, Y | ✕ use, ◯, □ weapon, △ jump, by the printed letters |
| L2, R2 | left and right hand |
| L1, R1 | sprint, shout; in menus the same as L2, R2 |
| Select, Start | menus, journal; L2 + Start saves, R2 + Start loads |
| Menu, or Select + Start, held 1.5 s | quit |
| Select + Start, pressed briefly | the engine's numbers on the screen, on and off |

With one stick, L1 and the four letters look around; without any, the D-pad walks as well. There is no sprint then.

## Headless tests

`build.sh`, `bridge.cmake`, `scene.cpp` and `smoke.py` are from the first stage of the project: they build two of upstream's tests (v1.0.0) for the device and run them over SSH in a temporary folder.

## License

MIT, for this repository's code only. OpenSK-Vita is MIT licensed by its authors. Skyrim belongs to Bethesda; you need your own copy of the [2011 release](https://store.steampowered.com/app/72850/The_Elder_Scrolls_V_Skyrim/), the Special Edition does not work. Do not share converted data: it is made from the game's files.
