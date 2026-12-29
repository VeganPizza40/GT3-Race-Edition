#!/bin/sh
# Adds GT3: Race Edition to ROCKNIX's Ports. Run from the unpacked folder; running it again is safe.
set -e
APP=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PORTS=${PORTS_DIR:-/storage/roms/ports}
NAME="GT3 Race Edition"
chmod +x "$APP/gt3r" "$APP/launch.sh"
mkdir -p "$PORTS/images"
cp "$APP/icon.png" "$PORTS/images/gt3-race-edition-icon.png"
printf '#!/bin/bash\n"%s/launch.sh"\n' "$APP" > "$PORTS/$NAME.sh"
chmod +x "$PORTS/$NAME.sh"
python3 - "$PORTS/gamelist.xml" "$NAME" <<'PY'
import os, sys
import xml.etree.ElementTree as ET
path, name = sys.argv[1:]
root = ET.parse(path).getroot() if os.path.exists(path) else ET.Element("gameList")
key = f"./{name}.sh"
game = next((g for g in root.findall("game") if g.findtext("path") == key), None)
if game is None:
    game = ET.SubElement(root, "game")
for tag, text in {"path": key, "name": "GT3: Race Edition", "image": "./images/gt3-race-edition-icon.png",
                  "desc": "Gran Turismo 3 rebuilt as a racing sim. Needs your own GT3 disc image in the PS2 roms folder.",
                  "developer": "VeganPizza40"}.items():
    el = game.find(tag)
    if el is None:
        el = ET.SubElement(game, tag)
    el.text = text
ET.indent(root, "\t")
ET.ElementTree(root).write(path + ".new", encoding="utf-8", xml_declaration=True)
os.replace(path + ".new", path)
PY
curl -s -m 5 http://127.0.0.1:1234/reloadgames >/dev/null || true
echo "Installed: Ports > $NAME"
