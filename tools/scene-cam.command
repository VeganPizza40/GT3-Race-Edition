#!/bin/zsh
# Free camera for framing a home menu scene (src/app/screen_race_scene_edit.cpp). Double-click, pick a scene, frame it,
# press Enter in the game to save; the keys go to the save folder's scene-cam.txt (and the clipboard).
APP="$(cd "$(dirname "$0")" && pwd)/GT3 Race Edition.app/Contents/MacOS/gt3r"
DISC="${GT3R_SCENE_DISC:-$HOME/Documents/GT/Gran Turismo 3/GRANTURISMO3.iso}"
if pgrep -f "GT3 Race Edition.app/Contents/MacOS/gt3r" >/dev/null; then
  echo "The game is running: close it first, then run this again."; read -k1; exit 1
fi
F="$HOME/Library/Application Support/GT3RaceEdition/GT3RaceEdition/scene-cam.txt"
echo "Free camera — which scene?"
[ -f "$F" ] && echo "  0) where you last saved"
echo "  1) Tokyo R246, RAZO Silvia"
echo "  2) Seattle T1, Corvette C5R"
echo "  3) another course and car"
read "n?> "
case $n in
  0) KEYS="$(cat "$F")" ;;
  1) KEYS="course=akasaka,car=razo_silvia_01,scene_pos=3830:3.8,scene_f=1.0,scene_focus=1.4,scene_lights=1,tod=13,scene_contrast=0.04:0.22,scene_saturation=1.2,scene_cam=1.05:-0.3:3.2:-4.5:2.7:55:-6" ;;
  2) KEYS="course=seattle,car=corvette_cr5_00,scene_pos=500.97:13.31:-69.85,scene_f=5.6,scene_focus=9,scene_lights=1,tod=18,scene_contrast=0.04:0.22,scene_saturation=1.2,scene_cam=4.24:-0.92:-9.72:-153.95:4.58:15:-0.01" ;;
  *) read "c?Course id (e.g. seattle, akasaka, laguna): "; read "k?Car id (e.g. corvette_cr5_00): "; read "t?Hour of day (e.g. 13): "
     KEYS="course=$c,car=$k,scene_lights=1,tod=${t:-13},scene_f=0" ;;
esac
cat <<'H'

  W A S D        move              R / F       up / down
  arrows / drag  look              Q / E       tilt
  Z / X / wheel  zoom (fov)        [ / ]       focus nearer / farther    0  focus on the car
  , / .          more / less blur  B           blur on / off
  I / K          car along lap     J / L       car left / right          U / O  turn the car
  Shift fast   Alt slow   Enter save   H hide the readout   Cmd+Q quit

H
GT3R_RACE="$KEYS,music=0,scene=1,scene_edit=1" "$APP" --screen race --visible "$DISC" >/dev/null 2>&1
[ -f "$F" ] && { echo "Last saved:"; cat "$F"; echo; }
