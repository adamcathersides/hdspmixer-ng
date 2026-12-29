#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Makes the AppImage of what cmake --install left in APPDIR/usr. Runs in the build
# container, see ../container-build.sh.
#
#   bundle.sh APPDIR QT RUNTIME RUNTIME_VERSION RESULT
#
# QT is the directory of one architecture, as gcc_64. RUNTIME is the program that
# mounts the rest and starts AppRun.
set -euo pipefail
appdir=$1 qt=$2 runtime=$3 runtime_version=$4 result=$5
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
usr=$appdir/usr
qt_version=$("$qt/bin/qtpaths6" --query QT_VERSION)

# All that is loaded by name. If one is missing here, this fails; if the window needs
# another, the check does.
plugins=(
    platforms/libq{xcb,wayland-egl,wayland-generic,offscreen}.so
    xcbglintegrations/libqxcb-{egl,glx}-integration.so
    wayland-shell-integration/libxdg-shell.so
    wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
    wayland-decoration-client/lib{adwaita,bradient}.so
    platforminputcontexts/lib{compose,ibus}platforminputcontextplugin.so
    iconengines/libqsvgicon.so
    imageformats/libqsvg.so
)
qml=(QtQml QtQml/Models QtQml/WorkerScript QtQuick QtQuick/Layouts QtQuick/Templates QtQuick/Window)

for plugin in "${plugins[@]}"; do
    install -D -m 755 -t "$usr/plugins/${plugin%/*}" "$qt/plugins/$plugin"
done
for module in "${qml[@]}"; do
    mkdir -p "$usr/qml/$module"
    cp "$qt/qml/$module"/{qmldir,*.so} "$usr/qml/$module/"
done
cat >"$usr/bin/qt.conf" <<EOF
[Paths]
Prefix=..
Plugins=plugins
QmlImports=qml
EOF

# The libraries that these need, and those that they need, and so on.
licences=$usr/share/doc/hdspmixer-ng
programs() { find "$usr" -type f \( -name '*.so' -o -name '*.so.*' -o -path '*/bin/hdspmixer*' \); }
mkdir -p "$usr/lib"
mapfile -t files < <(programs)
for ((i = 0; i < ${#files[@]}; ++i)); do
    for name in $(objdump -p "${files[i]}" | awk '$1 == "NEEDED" { print $2 }'); do
        [[ ! -e $usr/lib/$name ]] && ! grep -qxF "$name" "$here/excludelist" || continue
        if [[ -e $qt/lib/$name ]]; then
            library=$qt/lib/$name
        else
            library=$(ldconfig -p | awk -v name="$name" '$1 == name && /x86-64/ { print $NF; exit }')
            [[ -n $library ]] || { echo "$name is missing, for ${files[i]}" >&2; exit 1; }
            # dpkg knows it by the path that is not through the link /lib.
            package=$(dpkg -S "$(readlink -f "$library")" | cut -d: -f1)
            install -D -m 644 "/usr/share/doc/$package/copyright" "$licences/$package/copyright"
        fi
        install -m 755 "$library" "$usr/lib/$name"
        files+=("$usr/lib/$name")
    done
done
# RPATH and not RUNPATH: it goes before a LD_LIBRARY_PATH from outside.
for file in "${files[@]}"; do
    patchelf --force-rpath --set-rpath "\$ORIGIN/$(realpath --relative-to="${file%/*}" "$usr/lib")" "$file"
done

for text in LGPL-3 GPL-3 LGPL-2.1; do
    install -m 644 "/usr/share/common-licenses/$text" "$licences/"
done
install -m 644 "$qt"/sbom/qt{base,declarative,svg,wayland,websockets}-"$qt_version".spdx "$licences/"
install -D -m 644 /usr/share/doc/libicu72/copyright "$licences/icu/copyright" # the licence of 73 is the same
sed "s/@QT_VERSION@/$qt_version/g; s/@QT_SERIES@/${qt_version%.*}/g; s/@RUNTIME_VERSION@/$runtime_version/" \
    "$here/Qt.txt" >"$licences/Qt.txt"

# An AppImage has no use for the systemd unit, which has the path of an installed program.
rm -r "$usr/lib/systemd"
install -m 755 "$here/AppRun" "$appdir/AppRun"
cp "$usr/share/applications/hdspmixer-ng.desktop" "$usr/share/icons/hicolor/scalable/apps/hdspmixerng.svg" "$appdir/"
ln -s hdspmixerng.svg "$appdir/.DirIcon"

mksquashfs "$appdir" "$result.squashfs" -root-owned -noappend -no-progress -comp zstd -Xcompression-level 19
cat "$runtime" "$result.squashfs" >"$result"
rm "$result.squashfs"
chmod 755 "$result"
