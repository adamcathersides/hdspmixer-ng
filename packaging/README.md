# Packages

| Target | System | Package |
|---|---|---|
| `fedora` | Fedora 45 | `.rpm` |
| `deb` | Debian 13 and Ubuntu 26.04 LTS | `.deb` |
| `arch` | Arch Linux | `.pkg.tar.zst` |
| `appimage` | Debian 12, Ubuntu 24.04 LTS, Linux Mint 22, and newer systems without a package | `.AppImage` |

All are for x86-64. The `.deb` is built on Debian 13, which has the older Qt, and tried
on both systems.

Ubuntu 24.04 LTS, Linux Mint 22 and Debian 12 have Qt 6.4, and 6.6 is needed. There is no
package for them, but the AppImage has its own Qt 6.8 inside.

Not supported: systems older than Debian 12, such as Ubuntu 22.04. The AppImage needs
glibc 2.36 or newer.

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

## AppImage

`hdspmixer-ng-*.AppImage` starts the window, and with `--service` as the first argument
the service, `hdspmixerd`, with the arguments after it.

The files in an AppImage are there only while the process that it was started with runs.
So the window starts the service as `<AppImage> --service`, with the files once more, and
never the `hdspmixerd` beside itself: that would crash when the window closes.

For the same reason the file must not be overwritten while the service runs. Stop it
first: `<AppImage> --service --stop`.

It installs no systemd unit, ignores one that is installed, and does not offer to start at
login. The site has a unit of systemd for the user to add (`reference/service`). It needs
`KillMode=process`: else systemd also ends the process that mounts the files, and the
service crashes in the middle of its own end. That process ends by itself after the service,
and takes the mount away; with `mixed` it is killed, and the mount stays.

It is made by `appimage/bundle.sh`, with a pinned Qt from Qt's own server. The libraries in
`appimage/excludelist` are taken from the system. The versions and checksums of the
downloads are in `container-build.sh` and `appimage/aqt.txt`.

It needs `fusermount3` on the system, but not libfuse2. Without it,
`--appimage-extract-and-run` unpacks it: the window's files to `/tmp`, and the service's to
`~/.cache/hdspmixer-ng/`. The present runtime leaves them there, about 95 MB for each. The check does that, if the container
cannot mount. To check it as on a desktop, set `HDSPMIXER_DOCKER_RUN` to `"docker run --rm -i
--init --device /dev/fuse --cap-add SYS_ADMIN --security-opt apparmor=unconfined"`.

## Build

    packaging/build.sh fedora        # or deb, arch, appimage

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

With `HDSPMIXER_CCACHE=1`, what the compiler makes is kept in `build/ccache-TARGET/`, and
the next build of the same target compiles only what has changed.

## On GitHub

The workflow `packages.yml` builds and checks all targets for each pull request and each
push to `main`, with a compiler cache for each target. A new push to a pull request ends
the run before it. If only documentation has changed, nothing is built, and the four checks
pass at once: `.github/scripts/changes.sh` has the list.

For a pull request, the programs for Fedora are linked without LTO (`HDSPMIXER_QUICK_LINK=1`),
which saves some minutes. `main` has it, and so has a pull request that changes the version.

## Release

The version is in `CMakeLists.txt` and nowhere else. To release, raise it there,
commit, and push a tag with the same number, such as `v0.2.0`. The workflow
`packages.yml` makes a GitHub release with `SHA256SUMS`. A tag that is not the version fails.

The packages are not built again if there are any of the same files:

1. Those of the pull request that changed the version, if nothing else was merged in between. The
   tag can be pushed right after the merge. Pull requests from forks do not count.
2. Else those of `main` for that commit. The release waits for them if necessary.
3. If there are none, or a build failed, it builds them.

The release is marked as the latest. The names of its files have no version, for the links
in `README.md` and on the site, which always give the latest. The release begins with
`release-notes.md`: bring that up to date first.

The pictures in `README.md` are those of the site. `site/WRITING.md` says how to take them
again, if the window has changed.

For a new release of Fedora, Ubuntu or Debian, change the image in `build.sh` and
the table above.
