# OpenSK-KNULLI

Runs [OpenSK-Vita v1.1.0](https://github.com/j-w-i/OpenSK-Vita/releases/tag/v1.1.0), an open source engine for Skyrim (2011) on the PS Vita, on ARM64 Linux handhelds with a Mali GPU. Developed and tested on one device: an Anbernic RG34XX SP (Allwinner H700, Mali-G31, 720 × 480) with KNULLI.

**Playable, early.** There is no download: you build it, and you convert the data from your own copy of the game. This repository holds no game files, no upstream source and no binaries.

## How it works

The engine, its Vita renderer and its Vita program are compiled unchanged. This project puts the Vita's graphics library underneath them:

- `gles/gxm_gles.c`: SceGxm on OpenGL ES 3.1, on a thread of its own. Memory blocks are mapped GL buffers, so vertices, indices and uniforms are not copied.
- `gles/cg2essl.py`: translates the engine's Cg shaders to GLSL ES when you build.
- `gles/kes_*.c`: screen, buttons, sound and the few system calls the program uses, through EGL and SDL2.
- `gles/include/psp2/`: declarations of just those calls, written for this project. No Vita SDK is needed.
- `tools/osk_etc2.cpp`: rewrites the converted DXT textures as ETC2, which Mali GPUs can sample.

## Speed

The engine's own benchmark routes on the RG34XX SP, on its screen at 720 × 408 with vertical sync and everything already in the shader cache:

| Route | Average | 95 % of frames within | 99 % within |
|---|---|---|---|
| Riverwood, standing | 52 fps | 33.6 ms | 34.2 ms |
| Riverwood, walking | 56 fps | 33.3 ms | 34.3 ms |
| Sleeping Giant Inn | 57 fps | 33.0 ms | 33.9 ms |
| Whiterun, city | 49 fps | 33.9 ms | 50.4 ms |
| Whiterun, plains | 58 fps | 18.4 ms | 33.8 ms |
| Flight from Riverwood to Whiterun | 52 fps | 33.7 ms | 50.2 ms |

The first time a place is seen, new shaders are built and it stutters for a moment.

## What was tried

New game up to the execution in Helgen, making a character, walking, drawing and swinging a weapon, blocking, the journal, inventory, map and skills, saving, loading, music and sound output. Not tried: long sessions, dungeons, most quests, magic, the add-ons. What the engine itself does and does not have is described upstream.

Known: the picture is 16 : 9 and has black bars on a 3 : 2 screen (`KES_STRETCH=1` fills it). There is no music on the title screen, as upstream.

## Build

On Linux or WSL with Bash, CMake 3.20+, Ninja, Python 3 and the GNU AArch64 cross compiler. `SYSROOT` is a folder with `include/{EGL,GLES3,KHR,SDL2}` and your device's own `libmali.so` and `libSDL2.so` in `lib/`.

```bash
git clone --depth 1 --branch v1.1.0 https://github.com/j-w-i/OpenSK-Vita.git engine
bash build_gles.sh engine SYSROOT build            # -> build/opensk
```

Convert the data with upstream's converter ([its instructions](https://github.com/j-w-i/OpenSK-Vita/blob/v1.1.0/docs/INSTALL.md)), then the textures. This changes the files in place, so keep a copy or be ready to convert again; the folder is then for this port only.

```bash
bash tools/build_etc2.sh engine ETCPAK etc2        # ETCPAK: a checkout of github.com/wolfpld/etcpak
etc2/osk-etc2 DATA
```

## Install

In the ports folder of the device (`/userdata/roms/ports` on KNULLI):

```
Skyrim Vita.sh          from port/
opensk/opensk           the program
opensk/settings.sh      from port/
opensk/data/            the converted data: *.osk, *.oswz, *.oswf, opensk_manifest.txt, etc2.txt
```

`opensk/data/quality.txt` holds the engine's settings; `m3 res=720x408` was used above.

| Button | |
|---|---|
| A, B, X, Y | ✕ use, ◯, □ weapon, △ jump, by the printed letters (`KES_PAD=position`: by place) |
| L2, R2 | left and right hand |
| L1, R1 | sprint, shout; in menus the same as L2, R2 |
| Select, Start | menus, journal; L2 + Start saves, R2 + Start loads |
| Menu, held 1.5 s | quit |

## Headless tests

`build.sh`, `bridge.cmake`, `scene.cpp` and `smoke.py` are from the first stage of the project: they build two of upstream's tests (v1.0.0) for the device and run them over SSH in a temporary folder.

## License

MIT, for this repository's code only. OpenSK-Vita is MIT licensed by its authors. Skyrim belongs to Bethesda; you need your own copy of the [2011 release](https://store.steampowered.com/app/72850/The_Elder_Scrolls_V_Skyrim/), the Special Edition does not work. Do not share converted data: it is made from the game's files.
