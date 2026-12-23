#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs in a container, as root. See build.sh.
# Leaves the package in out/package, and what the check needs in out.
set -euo pipefail
target=$1 version=$2
tree=/hdspmixer
work=/tmp/build
out=$tree/out
maintainer='hdspmixer-ng developers <packages@example.invalid>'

useradd -m builder
mkdir -p "$out/package" "$work"

# No more than 3 at a time: each compiler takes up to 1 GB, and nproc does not know
# what docker allows.
jobs=$(nproc)
((jobs <= 3)) || jobs=3

# The tests want a user who is not root, UTF-8 and no display.
as_builder() {
    install -d -m 700 -o builder /tmp/runtime
    runuser -u builder -- env HOME=/home/builder LANG=C.UTF-8 LC_ALL=C.UTF-8 \
        QT_QPA_PLATFORM=offscreen XDG_RUNTIME_DIR=/tmp/runtime \
        CMAKE_BUILD_PARALLEL_LEVEL="$jobs" CTEST_PARALLEL_LEVEL="$jobs" RPM_BUILD_NCPUS="$jobs" "$@"
}

case $target in
debian | ubuntu)
    export DEBIAN_FRONTEND=noninteractive
    . /etc/os-release
    suffix=$ID$VERSION_ID
    # Not "~", which GitHub changes in the names of files.
    package_version=$version-1+${suffix/debian/deb}
    source=$work/hdspmixer-ng-$version
    cp -r "$tree" "$source"
    rm -r "$source/out"
    cat >"$source/debian/changelog" <<EOF
hdspmixer-ng ($package_version) $VERSION_CODENAME; urgency=medium

  * Version $version.

 -- $maintainer  $(date -R)
EOF
    apt-get update -q
    apt-get install -qy --no-install-recommends build-essential pkg-config
    apt-get build-dep -qy --no-install-recommends "$source"
    chown -R builder "$work"
    as_builder env -C "$source" DEB_BUILD_OPTIONS="noautodbgsym parallel=$jobs" dpkg-buildpackage -b -us -uc
    cp "$work"/*.deb "$out/package/"
    ;;
fedora)
    dnf -qy install rpm-build dnf5-plugins pkgconf-pkg-config
    spec=$tree/packaging/fedora/hdspmixer-ng.spec
    dnf -qy builddep -D "app_version $version" "$spec"
    tar -czf "$work/hdspmixer-ng-$version.tar.gz" -C "$tree" --exclude=./out \
        --transform "s,^\.,hdspmixer-ng-$version," .
    chown -R builder "$work"
    as_builder rpmbuild -bb -D "_topdir $work" -D "_sourcedir $work" -D "app_version $version" "$spec"
    find "$work/RPMS" -name 'hdspmixer-ng-[0-9]*.rpm' -exec cp {} "$out/package/" \;
    ;;
arch)
    pacman -Syu --noconfirm --needed base-devel
    startdir=$tree/packaging/arch
    . "$startdir/PKGBUILD"
    pacman -S --noconfirm --needed "${depends[@]}" "${makedepends[@]}"
    chown -R builder "$startdir"
    as_builder env -C "$startdir" PACKAGER="$maintainer" BUILDDIR="$work" PKGDEST="$work" makepkg
    cp "$work"/*.pkg.tar.zst "$out/package/"
    ;;
esac

# For the check: takes the picture of the installed program's window.
g++ -std=c++20 -shared -fPIC -o "$out/window_picture.so" "$tree/packaging/window_picture.cpp" \
    $(pkg-config --cflags --libs Qt6Quick)
