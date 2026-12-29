#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds a package in a container, tries it in a fresh one of each system that it
# is for, and puts it in dist/. Needs only Docker.
#
#   packaging/build.sh fedora|deb|arch|appimage [build|check [IMAGE]]
#   packaging/build.sh --version      prints the version in CMakeLists.txt
#
# With IMAGE it checks on that one of the target's systems only.
# With "build" or "check" it does only that half; the first leaves its result in
# build/package-TARGET for the second.
# HDSPMIXER_DOCKER_RUN: the command that runs a container with the source tree on
# its standard input, in place of "docker run --rm -i --init". For example with
# limits: "docker run --rm -i --init --memory 4g --cpus 4".
# HDSPMIXER_CCACHE: if set, what the compiler makes is kept in build/ccache-TARGET for
# the next build.
# HDSPMIXER_JOBS: how many compilers run at a time, 3 if not set. Each takes up to 1 GB.
# HDSPMIXER_TEST_JOBS: how many tests run at a time, 3 if not set. Many only wait.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
version=$(sed -n 's/^project(.* VERSION \([0-9.]*\) .*/\1/p' "$root/CMakeLists.txt")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "No version in CMakeLists.txt" >&2; exit 1; }

target=${1:-}
case $target in
    --version) echo "$version"; exit ;;
    fedora) image=fedora:45 check_images=(fedora:45) ;;
    # The older of the two: a program works with a newer Qt than it was built with.
    deb) image=debian:13 check_images=(debian:13 ubuntu:26.04) ;;
    arch) image=archlinux:latest check_images=(archlinux:latest) ;;
    # The oldest system that it is for: a program needs the C library that it was built
    # with, or a newer one. Qt does not come from there.
    appimage) image=debian:12 check_images=(debian:12 ubuntu:24.04) ;;
    *) echo "Usage: $0 fedora|deb|arch|appimage|--version" >&2; exit 2 ;;
esac
stage=${2:-all}
case $stage in all | build | check) ;; *) echo "Not a stage: $stage" >&2; exit 2 ;; esac
if [[ -n ${3:-} ]]; then
    [[ " ${check_images[*]} " == *" $3 "* ]] || { echo "Not a system of $target: $3" >&2; exit 2; }
    check_images=("$3")
fi
read -ra docker <<<"${HDSPMIXER_DOCKER_RUN:-docker run --rm -i --init}"
built=$root/build/package-$target

# run IMAGE STAGE FILES... runs packaging/container-STAGE.sh in a new container, with the
# files in /hdspmixer, and writes what it leaves in /hdspmixer/out as a tar archive.
# Streams, not mounts: nothing in there can change the tree, and no file belongs to
# root afterwards.
run() {
    local image=$1 stage=$2; shift 2
    tar -c --owner=0 --group=0 "$@" | "${docker[@]}" "$image" bash -c '
        set -e
        mkdir /hdspmixer
        tar -x -C /hdspmixer
        bash "/hdspmixer/packaging/container-$0.sh" "$@" </dev/null >&2
        tar -c -C /hdspmixer/out .' "$stage" "$target" "$version" "${image/:/-}" "${HDSPMIXER_JOBS:-}" "${HDSPMIXER_TEST_JOBS:-}"
}

if [[ $stage != check ]]; then
    echo "== $target: build in $image"
    rm -rf "$built"
    mkdir -p "$built"
    cache=()
    if [[ -n ${HDSPMIXER_CCACHE:-} ]]; then
        mkdir -p "$root/build/ccache-$target/ccache"
        cache=(-C "$root/build/ccache-$target" ccache)
    fi
    # Named one by one, so that nothing else that lies around gets into a package.
    run "$image" build -C "$root" CMakeLists.txt COPYING README.md data debian packaging src tests tools "${cache[@]}" |
        tar -x -C "$built"
    if ((${#cache[@]})); then
        rm -r "$root/build/ccache-$target/ccache"
        mv "$built/ccache" "$root/build/ccache-$target/"
    fi
fi
if [[ $stage != build ]]; then
    mkdir -p "$root/dist/pictures"
    for image in "${check_images[@]}"; do
        echo "== $target: install, start and remove in a fresh $image"
        run "$image" check -C "$root" packaging -C "$built" package window_picture.so |
            tar -x -C "$root/dist/pictures"
    done
    cp "$built"/package/* "$root/dist/"
    echo "== $target: done"
    ls -l "$built/package"
fi
