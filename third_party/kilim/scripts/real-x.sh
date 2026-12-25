#!/bin/sh
# real-x.sh PROGRAM: runs it on a real X server (Xorg without a screen) whose mouse is the
# one scripts/stand-in/mouse.py makes. Lines written to $KILIM_MOUSE move that mouse. For
# CI: needs sudo, the uinput kernel module, and Xorg with its dummy and libinput drivers.
set -e
dir=$(mktemp -d)
sudo modprobe uinput
mkfifo "$dir/mouse"
sudo python3 scripts/stand-in/mouse.py "$dir/mouse" > "$dir/event" &
until [ -s "$dir/event" ]; do sleep 0.1; done
cat > "$dir/xorg.conf" <<X
Section "ServerFlags"
  Option "AutoAddDevices" "false"
EndSection
Section "Device"
  Identifier "none"
  Driver "dummy"
EndSection
Section "Screen"
  Identifier "screen"
  Device "none"
  DefaultDepth 24
  SubSection "Display"
    Modes "1024x768"
  EndSubSection
EndSection
Section "InputDevice"
  Identifier "mouse"
  Driver "libinput"
  Option "Device" "$(cat "$dir/event")"
  Option "AccelProfile" "flat"
EndSection
Section "ServerLayout"
  Identifier "layout"
  Screen "screen"
  InputDevice "mouse" "CorePointer"
EndSection
X
sudo Xorg :77 -config "$dir/xorg.conf" -noreset -ac -logfile "$dir/xorg.log" > /dev/null 2>&1 &
i=0
until [ -S /tmp/.X11-unix/X77 ]; do
  i=$((i + 1))
  [ $i -lt 100 ] || { cat "$dir/xorg.log"; exit 1; }
  sleep 0.1
done
code=0
DISPLAY=:77 KILIM_MOUSE="$dir/mouse" timeout 60 "$1" || code=$?
sudo pkill Xorg || true
sudo pkill -f stand-in/mouse.py || true
exit $code
