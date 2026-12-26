# OpenSK-KNULLI

Runs [OpenSK-Vita v1.1.1](https://github.com/j-w-i/OpenSK-Vita/releases/tag/v1.1.1), an open source engine for Skyrim (2011) on the PS Vita, on ARM64 Linux handhelds. One program and one launcher for all of them, with PortMaster or without it. Developed on an Anbernic RG34XX SP with KNULLI, also tested on an Anbernic RG DS with BananaOS.

**Playable, early.** There is no download: you build it, and you convert the data from your own copy of the game. This repository holds no game files, no upstream source and no binaries.

## Where it runs

It needs a 64-bit system, OpenGL ES 3.1, glibc 2.17 or newer, SDL2, about 7 GB on the card and 520 MB of free memory. That is a handheld with 1 GB, if its menu does not keep too much of it.

| System | |
|---|---|
| KNULLI | Runs: RG34XX SP (Allwinner H700, Mali-G31, Mali's own driver), 720 × 480 |
| BananaOS | Runs: RG DS (Rockchip RK3568, Mali-G52, Mesa's Panfrost), 640 × 480 on the upper screen. An earlier version, standing still and on benchmark routes; not played yet |
| muOS, ROCKNIX, AmberELEC, ArkOS, dArkOS, spruceOS, CrossMix and others with PortMaster | Made for them, not started there yet |

What to expect of the chips:

| Chip | Handhelds, for example | |
|---|---|---|
| Allwinner H700 | RG35XX Plus / H / SP, RG28XX, RG34XX, RG40XX, RG CubeXX | the chip it was developed on: 40 fps |
| Rockchip RK3566, RK3568 | RG353, RG503, RGB30, X55, Miyoo Flip, RG DS | 40 fps on the RG DS |
| Rockchip RK3326 | R36S, R33S, RG351, ODROID-GO Advance | slower: fewer things in the distance, a smaller world, or 30 fps |
| RK3399, S922X, Snapdragon | RG552, ODROID-GO Ultra, Retroid Pocket 5, Odin 2 | faster: they start with a larger picture |
| Allwinner A133P | TrimUI Smart Pro, Brick | another make of graphics chip (PowerVR), the least certain |
| Mali-400, Mali-450, anything with 32 bits | Miyoo Mini, RG35XX (2023), NextOS's boxes | impossible |

Without such a handheld at hand this much was checked: the launcher in imitations of muOS, dArkOS, ArkOS, ROCKNIX, spruceOS and a Miyoo Flip, on a PC, with PortMaster's files (its general `control.txt` was a stand-in); the package with PortMaster's own check; pictures of 480 × 320, 640 × 368, 640 × 480, 704 × 704 and 960 × 544; drivers without `GL_EXT_buffer_storage`; and a program that was slowed down on purpose. Reports are welcome, with `opensk/log.txt`.

## How it works

The engine, its Vita renderer and its Vita program are compiled as they are, but for the shape of the picture. This project puts the Vita's graphics library underneath them:

- `gles/gxm_gles.c`: SceGxm on OpenGL ES 3.1, on a thread of its own. Memory blocks are mapped GL buffers, so vertices, indices and uniforms are not copied. For drivers without `GL_EXT_buffer_storage`, and for Panfrost, it notes which pages were written to and copies those. (Panfrost searches the indices of every draw for the lowest and the highest one, in memory that is slow to read. Told the range with `glDrawRangeElements`, it went from 16 to 60 fps.)
- `gles/cg2essl.py`: translates the engine's Cg shaders to GLSL ES when you build.
- `gles/screen.py` and `kes_screen.c`: the Vita's picture is always 16 : 9. These change the few lines of the engine that say so, in copies made when you build: the view gets the screen's shape, 3 : 2 or 4 : 3 or square, menus keep their proportions and their panels reach the edges. They also mend a few things of the engine: hips that stay behind when a blow turns the chest, glowing armor that does not bend with the body, horses that stumble over a kerb.
- `gles/kes_hooks.c`: two things the engine does for the Vita's chip. That one shades only what is seen in the end, so solid things came sorted by material; a Mali shades whatever is nearest so far, so they now come in three bands of distance, near ones first, which makes the slowest places 3 to 18 % faster on an RG34XX SP. And the engine leaves out small distant things when there is no time for them: it now counts the pictures the screen had to go without, where it used to take nearly every picture for late, so places with time to spare show everything.
- `gles/kes_vsync.c`, `kes_smooth.c`: the pace of 40 pictures a second, smooth edges (four samples a pixel) wherever there is time for them, and the size at which the world is drawn.
- `gles/kes_pad.c`: Xbox buttons, in play, in the menus and on the pictures of buttons; PlayStation's as a choice.
- `gles/kes_*.c`: screen, buttons, sound and the few system calls the program uses, through SDL2. EGL and OpenGL ES are looked up when the program starts, and only old names of glibc are used, so that one file fits every system.
- `gles/include/psp2/`: declarations of just those calls, written for this project. No Vita SDK is needed.
- `tools/extras.sh`: what this port wants besides upstream's data: pictures of the Xbox buttons, the clothes and armor that the converter leaves out, and what can be seen from where in the walled cities.
- `tools/osk_etc2.cpp`: rewrites the converted DXT textures as ETC2, which Mali GPUs can sample.

## Speed

It runs at 40 fps, a pace that these chips can hold, where 60 only came and went. `KES_FPS` in `opensk/settings.sh` sets 30 or 60 instead. Between two refreshes of a 60 Hz screen there is no room for a 40th of a second, so a picture stays for one refresh, the next for two, always in turn.

On the RG34XX SP, in 16 saved games from all over the map, the slowest place known among them, walking: 38.0 to 39.7 fps (its screen has 59.6 Hz, so 39.7 is the most there can be). Upstream's benchmark routes, the worse of two runs each:

| Route | on average | 95 and 99 of 100 frames within |
|---|---|---|
| Riverwood, walking | 39.6 fps | 34.1 / 38.7 ms |
| Whiterun, city | 39.5 fps | 34.3 / 36.8 ms |
| Flight from Riverwood to Whiterun | 39.4 fps | 34.1 / 39.7 ms |

One to four pictures of a run took longer than 45 ms, the longest 53.

What it does to stay there: tiny things in the distance are left out, the world is drawn a little smaller than the screen (down to 70 % of its width and height; menus and texts stay as sharp as they are), edges are drawn without smoothing, larger things in the distance go. All of it comes back where there is time. Where even that leaves fewer than 34 fps, it goes on at an even 30, and tries 40 again some loading screens later.

On the RG DS (640 × 480, an earlier version), in three saved games, standing still: 39.9 fps, with smooth edges all the time. Without the pace and without smooth edges the same places ran at 45 to 48. It ran the routes at 47 to 60 before there was a pace; they have not been repeated.

The first time a shader is needed it has to be built, and the picture stutters. Those of most places are built ahead in the background, once, at the first start: that takes about two minutes on the RG34XX SP and 40 seconds on the RG DS. After that they are loaded on the title screen and while a place is loaded.

## What was tried

On the RG34XX SP: new game up to the roll call in Helgen, making a character, walking, drawing and swinging a weapon, blocking, riding, the journal, inventory, map, skills and magic menus, saving, loading, music and sound output. Opened and looked at, but not used in play: trading, containers, gifts, the workbenches, books, training, locks, levelling up. Not tried: long sessions, playing through quests and dungeons, the add-ons. What the engine itself does and does not have is described upstream; there is no music on the title screen, for one.

## Build

On Linux or WSL with Bash, CMake 3.20+, Ninja, Python 3 and the GNU AArch64 cross compiler. `SYSROOT` is a folder with `include/{EGL,GLES3,KHR,SDL2}` and any ARM64 `libSDL2.so` in `lib/`.

```bash
git clone --depth 1 --branch v1.1.1 https://github.com/j-w-i/OpenSK-Vita.git engine
bash build_gles.sh engine SYSROOT build            # -> build/opensk
```

Convert the data with upstream's converter ([its instructions](https://github.com/j-w-i/OpenSK-Vita/blob/v1.1.1/docs/INSTALL.md)), then what this port wants besides (`HOST` is the folder where upstream's tools were built, `SKYRIM` the game's `Data`), then the textures. This changes the files in place, so keep a copy or be ready to convert again; the folder is then for this port only.

```bash
bash tools/build_etc2.sh engine ETCPAK etc2        # ETCPAK: a checkout of github.com/wolfpld/etcpak
bash tools/extras.sh engine HOST SKYRIM DATA
etc2/osk-etc2 DATA
```

## Install

With PortMaster, as a package. The first line makes it, without game data; put it into the folder `autoinstall` of PortMaster and open PortMaster. Then copy the converted data to `opensk/data`. A newer package leaves settings, saves and data as they are.

```bash
bash tools/package.sh engine build/opensk opensk.zip
```

Or by hand, in the ports folder of the device:

```
Skyrim.sh               from port/
opensk/opensk           the program
opensk/settings.sh      from port/
opensk/data/            the converted data: *.osk, *.oswz, *.oswf, opensk_manifest.txt, etc2.txt
```

| System | Ports folder |
|---|---|
| KNULLI | `/userdata/roms/ports` |
| ROCKNIX, AmberELEC | `/storage/roms/ports` |
| ArkOS and its relatives | `/roms/ports`, or `/roms2/ports` on a second card |
| BananaOS | `roms/ports` on the card |
| muOS | `ROMS/Ports` for `Skyrim.sh`, `ports/opensk` for the folder |
| spruceOS | `Roms/PORTS` for `Skyrim.sh`, `Roms/ports/opensk` for the folder |

The launcher may have any name. [fnv-handheld](https://github.com/Darrel-954/fnv-handheld) has a `Skyrim.sh` as well: with both, give one another name.

[PortMaster](https://portmaster.games) should be installed, except on KNULLI and BananaOS: the launcher asks it about the buttons, the sticks and the screen.

The first start writes `opensk/data/quality.txt`, the engine's settings, with the size of the picture: that of the screen, or a smaller one of the same shape on large screens: about as many pixels as 720 × 480 has on small chips, up to 960 × 544 on larger ones. Fewer pixels are faster: try `m3 res=480x320` on a 3 : 2 screen, `m3 res=480x360` on a 4 : 3 one. Menus, compass and subtitles are drawn as large as the screen has room for, up to twice as large as on a Vita; `KES_UI` in `opensk/settings.sh` sets another size. The same file has the switches for the pace, smooth edges, the world's size, the buttons, a second or upright screen, and drivers that make trouble. `opensk/log.txt` tells what happened.

The buttons are those of Skyrim on an Xbox, by the printed letters:

| Button | |
|---|---|
| A, B, X, Y | use, the menus, draw or sheathe, jump |
| L2, R2 | left and right hand |
| L1, R1 | sprint, shout |
| L3, R3 | sneak, first or third person |
| D-pad | up and down the favorites, left and right the quick keys |
| Select, Start | wait, journal; L2 + Start saves, R2 + Start loads |
| Menu, or Select + Start, held 1.5 s | quit |
| Select + Start, pressed briefly | the engine's numbers on the screen, on and off |

Without L3 and R3, D-pad down sneaks and left changes the view. With one stick, L1 and the four letters look around; without any, the D-pad walks as well. There is no sprint then.

If A and B, X and Y are the wrong way round: Journal, System, Settings, Gameplay, "Swap A/B and X/Y".

PlayStation's buttons: Journal, System, Settings, Gameplay, "PlayStation Buttons". Then ✕ uses, ◯ sneaks, △ jumps, □ draws, Select has the menus, and the layout is the Vita's. Both can be changed under Controls.

## Headless tests

`build.sh`, `bridge.cmake`, `scene.cpp` and `smoke.py` are from the first stage of the project: they build two of upstream's tests (v1.0.0) for the device and run them over SSH in a temporary folder.

## License

MIT, for this repository's code only. OpenSK-Vita is MIT licensed by its authors. Skyrim belongs to Bethesda; you need your own copy of the [2011 release](https://store.steampowered.com/app/72850/The_Elder_Scrolls_V_Skyrim/), the Special Edition does not work. Do not share converted data: it is made from the game's files.
