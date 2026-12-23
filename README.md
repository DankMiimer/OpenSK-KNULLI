# OpenSK-KNULLI

Experimental ARM64 Linux integration for [OpenSK-Vita v1.0.0](https://github.com/j-w-i/OpenSK-Vita/releases/tag/v1.0.0). The target is local, offline rendering at 720 × 480 and 30 fps on the Anbernic RG34XX SP running KNULLI.

**Developer checkpoint only.** The engine's headless tests run on the handheld. No playable port, graphics backend, launcher, or gameplay frame rate is available yet.

## What works

- Cross-build the upstream host simulator and two integration tests for Cortex-A53 without editing upstream.
- Generate a small synthetic world with a grid of survey markers using upstream's test helpers. No game input is needed.
- Run the tests over SSH in an isolated temporary directory, verify executable hashes, and remove the test files.

On an RG34XX SP running KNULLI with Linux 4.9.170 aarch64, the quality and world tests exited successfully. The world test exercised static collision, crossing cell boundaries and interior/exterior door transitions. The generator wrote two nonempty synthetic archives. Loading and rendering those archives remains unverified. The simulator was built only.

## Reproduce the checkpoint

Use a Linux build host or WSL with Bash, Git, CMake 3.20+, Ninja, Python 3, the GNU AArch64 C and C++ cross compilers and zlib development headers. Set `TARGET` to an idle KNULLI device with a verified SSH host key and key-based login. Run from this checkout with a fresh external working directory.

```bash
export TARGET=root@your-handheld
base=$(mktemp -d)
git clone --depth 1 --branch v1.0.0 https://github.com/j-w-i/OpenSK-Vita.git "$base/engine"
test "$(git -C "$base/engine" rev-parse HEAD)" = 5d2192e1b7b7acfaa57dccfd587142eccc5870d2 || exit 1
mkdir -p "$base/sysroot"/{include,lib}
cp /usr/include/{zlib.h,zconf.h} "$base/sysroot/include/"
ssh -oBatchMode=yes -oStrictHostKeyChecking=yes "$TARGET" 'cat /usr/lib/libz.so.1' > "$base/sysroot/lib/libz.so"
bash build.sh "$base/engine" "$base/sysroot" "$base/build"
python3 smoke.py "$TARGET" "$base/build"
```

The runner expects KNULLI's local idle API, tmpfs at `/tmp`, tar, sha256sum and timeout. It sends only the two tests and the generator. Pass `--core-only` to skip generation. No firmware changes, game installation or clock changes are needed.

## Next milestone

Implement an OpenGL ES 3 backend for the engine's GPU callbacks and frame draw list. Verify terrain, static meshes and camera motion on a 720 × 480 offscreen surface before adding a visible SDL2 frontend. Report synthetic and gameplay performance separately. A 30 fps target allows 33.33 ms per frame.

## Data and license

MIT covers only this repository's original code. Supply upstream independently. We found no top-level license at the pinned revision and distribute no upstream source, linked binaries, drivers, converted archives or game content. Keep all such files outside this checkout.

Future real-data tests require a separately owned [Steam 2011 release](https://store.steampowered.com/app/72850/The_Elder_Scrolls_V_Skyrim/). Special Edition is incompatible with the [v1.0.0 converter](https://github.com/j-w-i/OpenSK-Vita/blob/v1.0.0/docs/INSTALL.md). No purchase is needed to reproduce this checkpoint.
