#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs in a container, as root. See build.sh.
# Leaves the package in out/package, and what the check needs in out.
set -euo pipefail
target=$1 version=$2 quick_link=${4:-}
tree=/hdspmixer
work=/tmp/build
out=$tree/out
maintainer='hdspmixer-ng developers <noreply@github.com>'

useradd -m builder
mkdir -p "$out/package" "$work"

# No more than 3 at a time: each compiler takes up to 1 GB, and nproc does not know
# what docker allows.
jobs=$(nproc)
((jobs <= 3)) || jobs=3

# With a compiler cache from build.sh: out of the tree, which goes into the package's source.
launcher=()
if [[ -d $tree/ccache ]]; then
    mv "$tree/ccache" "$work/ccache"
    launcher=(CCACHE_DIR="$work/ccache" CCACHE_MAXSIZE=1G
        CMAKE_C_COMPILER_LAUNCHER=ccache CMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

# The tests want a user who is not root, UTF-8 and no display.
as_builder() {
    install -d -m 700 -o builder /tmp/runtime
    runuser -u builder -- env HOME=/home/builder LANG=C.UTF-8 LC_ALL=C.UTF-8 \
        QT_QPA_PLATFORM=offscreen XDG_RUNTIME_DIR=/tmp/runtime \
        CMAKE_BUILD_PARALLEL_LEVEL="$jobs" CTEST_PARALLEL_LEVEL="$jobs" RPM_BUILD_NCPUS="$jobs" "${launcher[@]}" "$@"
}

if ((${#launcher[@]})); then
    case $target in
    deb | appimage) apt-get update -q && apt-get install -qy --no-install-recommends ccache ;;
    fedora) dnf -qy install ccache ;;
    arch) pacman -Syu --noconfirm --needed ccache ;;
    esac
fi
started=$SECONDS

case $target in
deb)
    export DEBIAN_FRONTEND=noninteractive
    source=$work/hdspmixer-ng-$version
    cp -r "$tree" "$source"
    rm -r "$source/out"
    cat >"$source/debian/changelog" <<EOF
hdspmixer-ng ($version-1) unstable; urgency=medium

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
    # Only for the linker: the compiler does the same either way, so both can use one cache.
    link=()
    [[ -z $quick_link ]] || link=(-D "_pkg_extra_ldflags -fno-lto")
    as_builder rpmbuild -bb -D "_topdir $work" -D "_sourcedir $work" -D "app_version $version" "${link[@]}" "$spec"
    find "$work/RPMS" -name 'hdspmixer-ng-[0-9]*.rpm' -exec cp {} "$out/package/" \;
    ;;
arch)
    pacman -Syu --noconfirm --needed base-devel
    startdir=$tree/packaging/arch
    . "$startdir/PKGBUILD"
    pacman -S --noconfirm --needed "${depends[@]}" "${makedepends[@]}"
    chown -R builder "$startdir" "$work"
    as_builder env -C "$startdir" PACKAGER="$maintainer" BUILDDIR="$work" PKGDEST="$work" makepkg
    cp "$work"/*.pkg.tar.zst "$out/package/"
    ;;
appimage)
    # The last version of the 6.8 series that is on Qt's server for all.
    qt_version=6.8.3
    # Mounts the AppImage and starts it. Needs no libfuse2 on the system.
    runtime_version=20251108
    runtime_sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
    here=$tree/packaging/appimage
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -q
    # The second line is what Qt needs, the third what makes the AppImage.
    apt-get install -qy --no-install-recommends build-essential pkg-config cmake ninja-build libasound2-dev \
        libgl-dev libegl-dev libfontconfig1 libdbus-1-3 libglib2.0-0 libgssapi-krb5-2 libxkbcommon-x11-0 \
        libxcb-{cursor0,icccm4,image0,keysyms1,randr0,render-util0,shape0,sync1,xfixes0,xkb1} libx11-xcb1 \
        libwayland-{client0,cursor0,egl1} \
        python3-venv ca-certificates curl patchelf squashfs-tools libicu72
    curl -sSfL --retry 3 -o "$work/runtime" \
        "https://github.com/AppImage/type2-runtime/releases/download/$runtime_version/runtime-x86_64"
    sha256sum -c <<<"$runtime_sha256  $work/runtime"
    python3 -m venv "$work/venv"
    "$work/venv/bin/pip" install -q --no-cache-dir --only-binary=:all: --require-hashes -r "$here/aqt.txt"
    # It checks what it downloads against the checksums on Qt's server.
    env -C "$work" venv/bin/aqt install-qt linux desktop "$qt_version" linux_gcc_64 -O "$work/qt" \
        -m qtwebsockets --archives icu qtbase qtdeclarative qtsvg qtwayland
    qt=$work/qt/$qt_version/gcc_64
    export PKG_CONFIG_PATH=$qt/lib/pkgconfig
    cp -r "$tree" "$work/source"
    chown -R builder "$work"
    as_builder cmake -S "$work/source" -B "$work/build" -G Ninja -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_INSTALL_PREFIX=/usr
    as_builder cmake --build "$work/build"
    as_builder ctest --test-dir "$work/build" --output-on-failure
    DESTDIR=$work/AppDir cmake --install "$work/build" --strip
    bash "$here/bundle.sh" "$work/AppDir" "$qt" "$work/runtime" "$runtime_version" \
        "$out/package/hdspmixer-ng-$version-x86_64.AppImage"
    ;;
esac

if ((${#launcher[@]})); then
    as_builder ccache --show-stats
    # Only what this build used, so that it does not grow.
    as_builder ccache --evict-older-than "$((SECONDS - started + 60))s"
    as_builder ccache --zero-stats
    mv "$work/ccache" "$out/ccache"
fi

# For the check: takes the picture of the installed program's window.
g++ -std=c++20 -shared -fPIC -o "$out/window_picture.so" "$tree/packaging/window_picture.cpp" \
    $(pkg-config --cflags --libs Qt6Quick)
