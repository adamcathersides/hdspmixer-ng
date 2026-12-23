# Packages

| Target | System | Package |
|---|---|---|
| `fedora` | Fedora 45 | `.rpm` |
| `ubuntu` | Ubuntu 26.04 LTS | `.deb` |
| `debian` | Debian 13 | `.deb` |
| `arch` | Arch Linux | `.pkg.tar.zst` |

All are for x86-64. Take the package for your system: the two `.deb` files need the
libraries of their own release.

Not supported, because Qt is older than 6.6: Ubuntu 24.04 LTS (6.4) and before,
Debian 12 (6.4) and before.

## Install

    sudo dnf install ./hdspmixer-ng-*.rpm              # Fedora
    sudo apt install ./hdspmixer-ng_*.deb              # Ubuntu, Debian
    sudo pacman -U hdspmixer-ng-*.pkg.tar.zst          # Arch

The package installs the systemd user unit, but neither enables it nor asks about it:
that is a question for each user, which a later version of the window will ask. The window starts the service when
needed; to have it at every login: `systemctl --user enable --now hdspmixerd`.
Before removing the package, undo that with `systemctl --user disable --now hdspmixerd`.
Your mixes in `~/.config/hdspmixer-ng/` stay when the package is removed.

The old `hdspmixer` (`alsa-tools-gui`, or `alsa-tools` on Fedora and Arch) may stay
installed, but do not run both at the same time.

## Build

    packaging/build.sh fedora        # or ubuntu, debian, arch

This needs Docker, about 3 GB of disk space for a while, and nothing else. It builds
the package and runs the tests in one container. In a second one without build tools it installs
the package, starts the window and the service with a simulated card, and removes the
package again. The package is then in `dist/`, and a picture of the window in
`dist/pictures/`.

`build` or `check` as a second argument does only that half. `HDSPMIXER_DOCKER_RUN`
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

For a new release of Fedora, Ubuntu or Debian, change the image in `build.sh` and
the table above.
