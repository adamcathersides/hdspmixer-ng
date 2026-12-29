# SPDX-License-Identifier: GPL-2.0-or-later
# packaging/container-build.sh passes app_version, because the version is in
# CMakeLists.txt.
%{!?app_version:%{error:app_version is not defined}}
# LTO takes minutes for all the test programs, and the other packages do not have it.
%global _lto_cflags %{nil}

Name:           hdspmixer-ng
Version:        %{app_version}
Release:        1%{?dist}
Summary:        Mixer for RME HDSP sound cards
# The fonts, which are built into the program, are under the OFL.
License:        GPL-2.0-or-later AND OFL-1.1
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.22
BuildRequires:  desktop-file-utils
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  systemd-rpm-macros
BuildRequires:  pkgconfig(alsa)
BuildRequires:  cmake(Qt6Quick) >= 6.6
BuildRequires:  cmake(Qt6QuickControls2) >= 6.6
BuildRequires:  cmake(Qt6QuickTest) >= 6.6
BuildRequires:  cmake(Qt6WebSockets) >= 6.6
Requires:       hicolor-icon-theme
# The QML modules are loaded by name, so rpmbuild does not see them. All that are
# used are in this package.
Requires:       qt6-qtdeclarative%{?_isa} >= 6.6
Recommends:     qt6-qtsvg%{?_isa}
Recommends:     qt6-qtwayland%{?_isa}

%description
Sets the levels of the hardware mixer on RME Hammerfall DSP cards: a mixer view
with inputs, playbacks and outputs, and a matrix view of every source and every
output.

A small service for each user, hdspmixerd, looks after the card in the background
and saves the mix. The window starts it when needed.

%prep
%autosetup

%build
%cmake -G Ninja -DHDSPMIXER_ANY_QT=ON -DCMAKE_INSTALL_DOCDIR=%{_licensedir}/%{name}
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/hdspmixer-ng.desktop
ctest --test-dir %{_vpath_builddir} --output-on-failure

# No scriptlets for the unit on purpose: whether it starts at login is up to the user.
%files
%license %{_licensedir}/%{name}/
%{_bindir}/hdspmixer-ng
%{_bindir}/hdspmixerd
%{_datadir}/applications/hdspmixer-ng.desktop
%{_datadir}/icons/hicolor/scalable/apps/hdspmixerng.svg
%{_userunitdir}/hdspmixerd.service
