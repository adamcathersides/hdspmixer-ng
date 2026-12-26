#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs in a fresh container, as root. See ../container-check.sh.
# Starts the AppImage with the simulated card on a system without Qt, checks that the
# service outlives the window, and leaves a picture of the window.
# In a container that can mount, it is mounted, as on a desktop: give docker
# --device /dev/fuse --cap-add SYS_ADMIN --security-opt apparmor=unconfined.
# Elsewhere it unpacks itself.
set -euo pipefail
package=$1 version=$2 system=$3
tree=/hdspmixer

fail() { echo "FAILED: $*" >&2; exit 1; }

# What every desktop has. Nothing that the AppImage should have brought along.
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
t64=
! apt-cache show libasound2t64 >/dev/null 2>&1 || t64=t64
apt-get install -qy --no-install-recommends "libasound2$t64" "libglib2.0-0$t64" libdbus-1-3 libgssapi-krb5-2 \
    libegl1 libgl1 libx11-6 libx11-xcb1 libfontconfig1 libfreetype6 libharfbuzz0b \
    libwayland-client0 libwayland-cursor0 libwayland-egl1 libzstd1 libxcb-glx0 fuse3
no_qt() { [[ -z $(find / -xdev -path /tmp -prune -o -path /home -prune -o -name 'libQt6*' -print) ]]; }
no_qt || fail "this container has Qt, so it proves nothing"

useradd -m tester
install -d -m 700 -o tester /tmp/runtime
# With a space, as a user might have it
app="/home/tester/My programs/${package##*/}"
install -D -m 755 "$package" "$app"
chown -R tester /home/tester
mode=()
as_tester() {
    runuser -u tester -- env -i -C / PATH=/usr/bin:/bin HOME=/home/tester LANG=C.UTF-8 \
        XDG_RUNTIME_DIR=/tmp/runtime QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "${mode[@]}" "$@"
}
if [[ -c /dev/fuse ]] && as_tester "$app" --version >/dev/null 2>&1; then
    echo "-- mounted"
else
    echo "-- unpacked, because this container cannot mount"
    mode=(APPIMAGE_EXTRACT_AND_RUN=1)
fi

pids() { grep -lx "$1" /proc/[0-9]*/comm 2>/dev/null | cut -d/ -f3; }
# Where the running program NAME has its files. Only its own user may know, as root in a
# container may not look into other processes.
place() { local exe; exe=$(as_tester readlink "/proc/$(pids "$1")/exe") && echo "${exe%/usr/bin/*}"; }
until_true() { local _; for _ in {1..200}; do ! "$@" || return 0; sleep 0.1; done; return 1; }
runs() { [[ -n $(pids "$1") ]]; }
ended() { ! runs "$1"; }
stop_service() {
    as_tester "$app" --service --stop --sim
    until_true ended hdspmixerd || fail "the service did not stop"
}

echo "-- files"
as_tester env -C /tmp/runtime "$app" --appimage-extract >/dev/null
root=/tmp/runtime/squashfs-root
for file in COPYING OFL.txt OFL-Liberation.txt LGPL-3 GPL-3 Qt.txt; do
    [[ -s $root/usr/share/doc/hdspmixer-ng/$file ]] || fail "$file is missing"
done
while read -r file; do
    libraries=$(ldd "$file")
    ! grep 'not found' <<<"$libraries" || fail "a library of $file is missing"
    ! grep libQt6 <<<"$libraries" | grep -v "=> $root/" || fail "$file uses another Qt"
done < <(find "$root" -name '*.so*' -o -path '*/bin/hdspmixer*')

echo "-- programs"
[[ $(as_tester "$app" --version) == "hdspmixer-ng $version" ]] || fail "the window's --version"
[[ $(as_tester "$app" --service --version) == "hdspmixerd $version" ]] || fail "the service's --version"
# With what a terminal from another AppImage may leave
mkdir /tmp/other
touch /tmp/other/libQt6{Core,Gui,Network}.so.6
[[ $(as_tester LD_LIBRARY_PATH=/tmp/other QT_PLUGIN_PATH=/tmp/other APPDIR=/tmp/other APPIMAGE=/usr/bin/false \
    "$app" --version) == "hdspmixer-ng $version" ]] || fail "it uses libraries from elsewhere"

echo "-- the service outlives the window"
as_tester "$app" --sim >/tmp/window.log 2>&1 &
until_true runs hdspmixerd || { cat /tmp/window.log; fail "the window did not start the service"; }
sleep 3
window_place=$(place hdspmixer-ng) service_place=$(place hdspmixerd) service=$(pids hdspmixerd)
echo "window:  $window_place"
echo "service: $service_place"
[[ -n $service_place && $window_place != "$service_place" ]] || fail "both use the same files"
variables=$(as_tester cat "/proc/$(pids hdspmixer-ng)/environ" | tr '\0' '\n')
! grep '^LD_' <<<"$variables" || fail "a path is left for other programs"
kill "$(pids hdspmixer-ng)"
wait
# Unpacked files are to be removed by the runtime at the end. That of 20251108 leaves
# them, a later one may not.
((!${#mode[@]})) || as_tester rm -rf "$window_place"
gone() { ! as_tester test -e "$1"; }
until_true gone "$window_place" || fail "the window's files are still there, so this proves nothing"
sleep 2
[[ $(pids hdspmixerd) == "$service" ]] || fail "the service ended with the window"
as_tester sh -c 'cat "$0"/usr/bin/hdspmixerd "$0"/usr/lib/*.so.* >/dev/null' "$service_place" ||
    fail "the service has lost its files"

# picture NAME VARIABLES... starts a window, which has to show the card, takes a picture
# and closes it. Unpacked, because the picture's library must not get into AppRun.
mkdir "$tree/out"
picture() {
    local file=$tree/out/$1.png; shift
    touch "$file"
    chown tester "$file"
    as_tester timeout 60 env APPDIR="$root" APPIMAGE="$app" "$@" \
        LD_PRELOAD="$tree/window_picture.so" WINDOW_PICTURE="$file" "$root/usr/bin/hdspmixer-ng" --sim 2>&1 | tee /tmp/window.log
    [[ -s $file ]] || fail "there is no picture"
    ! grep -iE 'qml|not installed|plugin' /tmp/window.log || fail "the window complained"
}
echo "-- it still answers, to another window"
picture "appimage-$system"
[[ $(pids hdspmixerd) == "$service" ]] || fail "that window had to start another service"
stop_service

echo "-- on X11 and Wayland"
apt-get install -qy --no-install-recommends xvfb weston xkb-data libgl1-mesa-dri >/dev/null
no_qt || fail "Qt came with the display servers"
runuser -u tester -- Xvfb :7 -screen 0 1600x1000x24 >/tmp/xvfb.log 2>&1 &
as_tester weston --backend=headless-backend.so --socket=wayland-7 --width=1600 --height=1000 >/tmp/weston.log 2>&1 &
until_true test -S /tmp/.X11-unix/X7 || { cat /tmp/xvfb.log; fail "no X server"; }
until_true test -S /tmp/runtime/wayland-7 || { cat /tmp/weston.log; fail "no Wayland server"; }
# Without the software backend: by OpenGL
picture "appimage-$system-x11" DISPLAY=:7 QT_QPA_PLATFORM=xcb QT_QUICK_BACKEND=
picture "appimage-$system-wayland" WAYLAND_DISPLAY=wayland-7 QT_QPA_PLATFORM=wayland QT_QUICK_BACKEND=
stop_service

echo "-- nothing left"
left=$(find /tmp /home/tester -name '.mount_*' -o -name 'appimage_extracted_*')
[[ -z $left || ${#mode[@]} != 0 ]] || fail "left: $left"
# The servers would keep the container.
kill $(jobs -p) 2>/dev/null || true
echo "All checks passed."
