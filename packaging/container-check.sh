#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs in a fresh container, as root. See build.sh.
# Installs the package with nothing but what it needs, starts it with the simulated
# card, leaves a picture of the window, and removes it.
set -euo pipefail
target=$1 version=$2 system=$3
tree=/hdspmixer
package=$(echo "$tree"/package/*) # exactly one: the next line fails otherwise
[[ -f $package ]]

fail() { echo "FAILED: $*" >&2; exit 1; }

case $target in
appimage)
    # Nothing is installed, so most of it is different.
    exec bash "$tree/packaging/appimage/check.sh" "$package" "$version" "$system"
    ;;
deb)
    export DEBIAN_FRONTEND=noninteractive
    # The images leave out documentation. Here it is to be checked.
    rm -f /etc/dpkg/dpkg.cfg.d/excludes
    apt-get update -q
    add() { apt-get install -qy --no-install-recommends "$@"; }
    remove() { apt-get purge -qy "$1"; }
    files() { dpkg -L hdspmixer-ng | grep -vx '/.'; }
    owner() { dpkg -S "$1"; }
    old=alsa-tools-gui
    ;;
fedora)
    add() { dnf -qy install --setopt=install_weak_deps=False "$@"; }
    remove() { dnf -qy remove --no-autoremove "$1"; }
    files() { rpm -ql hdspmixer-ng; }
    owner() { rpm -qf "$1"; }
    old=alsa-tools
    ;;
arch)
    pacman -Syu --noconfirm
    add() { if [[ -f $1 ]]; then pacman -U --noconfirm "$1"; else pacman -S --noconfirm "$1"; fi; }
    remove() { pacman -R --noconfirm "$1"; }
    files() { pacman -Qlq hdspmixer-ng | sed 's,/$,,'; }
    owner() { pacman -Qoq "$1"; }
    old=alsa-tools
    ;;
esac

add "$package"
for tool in gcc g++ cc clang cmake ninja make; do
    ! command -v "$tool" || fail "this container has build tools, so it proves nothing"
done

echo "-- files"
files | tee /tmp/files
for file in /usr/bin/hdspmixer-ng /usr/bin/hdspmixerd /usr/lib/systemd/user/hdspmixerd.service \
    /usr/share/applications/hdspmixer-ng.desktop \
    /usr/share/icons/hicolor/scalable/apps/hdspmixerng.svg; do
    [[ -f $file ]] || fail "$file is missing"
done
for licence in COPYING OFL.txt OFL-Liberation.txt; do
    file=$(grep "/$licence\$" /tmp/files) && [[ -s $file ]] || fail "$licence is missing"
done
grep -qx 'ExecStart=/usr/bin/hdspmixerd' /usr/lib/systemd/user/hdspmixerd.service || fail "the unit starts something else"

running() { grep -lx 'hdspmixerd\|hdspmixer-ng' /proc/[0-9]*/comm 2>/dev/null; }
echo "-- nothing is enabled or started"
enabled=$(find / -xdev -type l -name 'hdspmixerd*')
[[ -z $enabled ]] || fail "enabled: $enabled"
! running || fail "something was started"

echo "-- programs"
# For runuser, which the Fedora image has not. Only now, so that it cannot bring along
# what the package forgot to ask for.
[[ $target != fedora ]] || add util-linux
useradd -m tester
install -d -m 700 -o tester /tmp/runtime
as_tester() {
    runuser -u tester -- env -i -C / PATH=/usr/bin:/bin HOME=/home/tester LANG=C.UTF-8 \
        XDG_RUNTIME_DIR=/tmp/runtime QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "$@"
}
for program in hdspmixer-ng hdspmixerd; do
    libraries=$(ldd "/usr/bin/$program")
    ! grep 'not found' <<<"$libraries" || fail "a library of $program is missing"
    [[ $(as_tester "$program" --version) == "$program $version" ]] || fail "$program --version"
done

# They would tie the package to the Qt that it was built with, or break with the next.
! grep -q PRIVATE_API /usr/bin/hdspmixer-ng /usr/bin/hdspmixerd || fail "private functions of Qt are used"

echo "-- window and service"
picture=$tree/out/$system.png
mkdir "$tree/out"
touch "$picture"
chown tester "$picture"
as_tester LD_PRELOAD="$tree/window_picture.so" WINDOW_PICTURE="$picture" \
    timeout 60 hdspmixer-ng --sim 2>&1 | tee /tmp/window.log
[[ -s $picture ]] || fail "there is no picture"
! grep -iE 'qml|not installed|plugin' /tmp/window.log || fail "the window complained"
running >/dev/null || fail "the window did not start the service"
as_tester hdspmixerd --stop --sim
for _ in {1..50}; do running >/dev/null || break; sleep 0.1; done
! running || fail "the service did not stop"

echo "-- together with the old hdspmixer"
add "$old"
[[ -x /usr/bin/hdspmixer && -x /usr/bin/hdspmixer-ng ]] || fail "$old and this exclude each other"

echo "-- removed"
# The user's own: the mix, the log, and in the runtime folder the socket's lock.
rm -r /home/tester /tmp/runtime
remove hdspmixer-ng
while read -r path; do
    [[ ! -e $path && ! -L $path ]] || { [[ -d $path ]] && owner "$path" >/dev/null 2>&1; } || fail "left: $path"
done </tmp/files
left=$(find / -xdev -path "$tree" -prune -o -path /proc -prune -o \
    \( -name '*hdspmixer-ng*' -o -name '*hdspmixerd*' \) -print)
echo "$left"
[[ -z $left ]] || fail "left: $left"
echo "All checks passed."
