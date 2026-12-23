#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the package for one system in a container, tries it in a second, fresh
# one, and puts it in dist/. Needs only Docker.
#
#   packaging/build.sh fedora|ubuntu|debian|arch [build|check]
#   packaging/build.sh --version      prints the version in CMakeLists.txt
#
# With "build" or "check" it does only that half; the first leaves its result in
# build/package-TARGET for the second.
# HDSPMIXER_DOCKER_RUN: the command that runs a container with the source tree on
# its standard input, in place of "docker run --rm -i --init". For example with
# limits: "docker run --rm -i --init --memory 4g --cpus 4".
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
version=$(sed -n 's/^project(.* VERSION \([0-9.]*\) .*/\1/p' "$root/CMakeLists.txt")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "No version in CMakeLists.txt" >&2; exit 1; }

target=${1:-}
case $target in
    --version) echo "$version"; exit ;;
    fedora) image=fedora:45 ;;
    ubuntu) image=ubuntu:26.04 ;;
    debian) image=debian:13 ;;
    arch) image=archlinux:latest ;;
    *) echo "Usage: $0 fedora|ubuntu|debian|arch|--version" >&2; exit 2 ;;
esac
stage=${2:-all}
case $stage in all | build | check) ;; *) echo "Not a stage: $stage" >&2; exit 2 ;; esac
read -ra docker <<<"${HDSPMIXER_DOCKER_RUN:-docker run --rm -i --init}"
built=$root/build/package-$target

# run STAGE FILES... runs packaging/container-STAGE.sh in a new container, with the
# files in /hdspmixer, and writes what it leaves in /hdspmixer/out as a tar archive.
# Streams, not mounts: nothing in there can change the tree, and no file belongs to
# root afterwards.
run() {
    local stage=$1; shift
    tar -c --owner=0 --group=0 "$@" | "${docker[@]}" "$image" bash -c '
        set -e
        mkdir /hdspmixer
        tar -x -C /hdspmixer
        bash "/hdspmixer/packaging/container-$0.sh" "$@" </dev/null >&2
        tar -c -C /hdspmixer/out .' "$stage" "$target" "$version"
}

if [[ $stage != check ]]; then
    echo "== $target: build in $image"
    rm -rf "$built"
    mkdir -p "$built"
    # Named one by one, so that nothing else that lies around gets into a package.
    run build -C "$root" CMakeLists.txt COPYING README.md data debian packaging src tests tools |
        tar -x -C "$built"
fi
if [[ $stage != build ]]; then
    echo "== $target: install, start and remove in a fresh $image"
    mkdir -p "$root/dist/pictures"
    run check -C "$root" packaging -C "$built" package window_picture.so | tar -x -C "$root/dist/pictures"
    cp "$built"/package/* "$root/dist/"
    echo "== $target: done"
    ls -l "$built/package"
fi
