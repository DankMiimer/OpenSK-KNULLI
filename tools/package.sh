#!/usr/bin/env bash
# The port as a package for PortMaster, from a program you built. There is no game data in it: that goes to ports/opensk/data later.
#   bash tools/package.sh ENGINE PROGRAM OUT.zip [PICTURES]
# ENGINE: the checkout of OpenSK-Vita, for its license; PICTURES: a folder of your own with cover.png or .jpg and screenshot.png or .jpg.
# Put the file into PortMaster's folder autoinstall/ and open PortMaster. An older version's settings, saves and data stay.
set -euo pipefail
[ $# -ge 3 ] || { sed -n '2,5s/^# //p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")/.." && pwd)
python3 - "$here" "$@" <<'PY'
import pathlib, struct, sys, xml.etree.ElementTree as ET, zipfile
here, engine, program, out = map(pathlib.Path, sys.argv[1:5])
pictures = pathlib.Path(sys.argv[5]) if len(sys.argv) > 5 else None

elf = program.read_bytes()
if elf[:5] != b"\x7fELF\x02" or struct.unpack_from("<H", elf, 18)[0] != 183:
    sys.exit("%s is not a program for ARM64" % program)

files = {  # name in the package: (content, may be run)
    "Skyrim.sh": ((here / "port/Skyrim.sh").read_bytes(), True),
    "opensk/opensk": (elf, True),
    "opensk/settings.default": ((here / "port/settings.sh").read_bytes(), False),
    "opensk/port.json": ((here / "port/port.json").read_bytes(), False),
    "opensk/README.md": ((here / "README.md").read_bytes(), False),
    "opensk/licenses/LICENSE.OpenSK-KNULLI.txt": ((here / "LICENSE").read_bytes(), False),
    "opensk/licenses/LICENSE.OpenSK-Vita.txt": ((engine / "LICENSE").read_bytes(), False),
    "opensk/data/put the converted data here.txt": (b"The converted data of your own copy of the game goes into this folder. README.md tells how it is made.\n", False),
}
info = ET.parse(here / "port/gameinfo.xml")
for name in ("cover", "screenshot"):
    found = [p for p in (pictures / (name + e) for e in (".png", ".jpg")) if p.is_file()] if pictures else []
    if found:
        files["opensk/" + found[0].name] = (found[0].read_bytes(), False)
        if name == "cover":
            game = info.getroot().find("game")
            ET.SubElement(game, "image").text = "./opensk/" + found[0].name
files["opensk/gameinfo.xml"] = (b'<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(info.getroot(), encoding="utf-8") + b"\n", False)

with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for name, (content, run) in files.items():
        if name.endswith((".sh", ".json", ".xml", ".default")) and b"\r" in content:
            sys.exit("%s has Windows line ends" % name)
        i = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
        i.external_attr = (0o100755 if run else 0o100644) << 16
        i.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(i, content)
print("%s: %d files, %.1f MB" % (out, len(files), out.stat().st_size / 1e6))
PY
