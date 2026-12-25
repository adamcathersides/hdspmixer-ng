# Packages

| Target | System | Package |
|---|---|---|
| `fedora` | Fedora 45 | `.rpm` |
| `deb` | Debian 13 and Ubuntu 26.04 LTS | `.deb` |
| `arch` | Arch Linux | `.pkg.tar.zst` |

All are for x86-64. The `.deb` is built on Debian 13, which has the older Qt, and tried
on both systems.

Not supported, because Qt is older than 6.6: Ubuntu 24.04 LTS (6.4) and before,
Debian 12 (6.4) and before.

## Install

    sudo dnf install ./hdspmixer-ng-*.rpm              # Fedora
    sudo apt install ./hdspmixer-ng_*.deb              # Ubuntu, Debian
    sudo pacman -U hdspmixer-ng-*.pkg.tar.zst          # Arch

The package installs the systemd user unit, but does not enable it: that is up to each
user, and the window asks once. The window starts the service when needed. To have it
at every login without the window:
`systemctl --user enable --now hdspmixerd`. Undo that before removing the package:
`systemctl --user disable --now hdspmixerd`.

Your mixes in `~/.config/hdspmixer-ng/` stay when the package is removed.

The old `hdspmixer` (`alsa-tools-gui`, or `alsa-tools` on Fedora and Arch) may stay
installed, but do not run both at the same time.

## Build

    packaging/build.sh fedora        # or deb, arch

This needs Docker, about 3 GB of disk space for a while, and nothing else. It builds
the package and runs the tests in one container. In a fresh one of each system, without
build tools, it installs the package, starts the window and the service with a simulated
card, and removes the package again. The package is then in `dist/`, and a picture of
the window on each system in `dist/pictures/`.

`build` or `check` as a second argument does only that half, and an image after `check`,
such as `ubuntu:26.04`, checks on that system only. `HDSPMIXER_DOCKER_RUN`
is the command to run containers with, for example
`"docker run --rm -i --init --memory 4g --cpus 4"`.

On Arch, `makepkg -s` in `packaging/arch` does it without Docker. The `.deb` cannot be
built with `dpkg-buildpackage` alone, because `debian/changelog` is made by
`container-build.sh`.

## Release

The version is in `CMakeLists.txt` and nowhere else. To release, raise it there,
commit, and push a tag with the same number, such as `v0.2.0`. The workflow
`packages.yml` builds all targets, and makes a GitHub release of them with
`SHA256SUMS` if all succeed. A tag that is not the version fails.

The release is marked as the latest. Each package is there twice, once without the version
in its name, for the links in `README.md` and `docs/install.md`. The release begins with `release-notes.md`: bring that
up to date first.

The pictures in `docs/images/` come from a simulated card. To take one again, if the
window has changed:

    build/screenshot --size 1600x960 --link --roles --snapshots --still docs/images/mixer.png

`matrix.png` has `--matrix` in place of `--snapshots`, `midi-settings.png` has
`--settings --midi none`, and `light.png` has `--look theme=light` in addition.

For a new release of Fedora, Ubuntu or Debian, change the image in `build.sh` and
the table above.
