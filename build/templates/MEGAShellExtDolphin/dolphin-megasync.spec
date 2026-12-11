Name:       dolphin-megasync
Version:    EXT_VERSION
Release:    %(cat MEGA_BUILD_ID 2>/dev/null || echo "1").1
Summary:    MEGA Desktop App plugin for Dolphin
License:    LicenseRef-MEGA-Limited-Code-Licence
Url:        https://mega.io/desktop
Source0:    dolphin-megasync_%{version}.tar.gz
Vendor:     MEGA Limited
Packager:   MEGA Linux Team <linux@mega.io>

# Built for the KDE Frameworks version of the distribution's Dolphin: CMake takes 6 when its KIO
# development files are installed, otherwise 5
BuildRequires: cmake, gcc-c++
# package names: the build server checks them against installed packages
%if 0%{?suse_version}
BuildRequires: kf6-extra-cmake-modules, kf6-kio-devel
%else
BuildRequires: extra-cmake-modules
%if 0%{?rhel} && 0%{?rhel} < 10
BuildRequires: kf5-kio-devel
%else
BuildRequires: kf6-kio-devel
%endif
%endif

Recommends: dolphin, megasync >= 5.3.0

%description
Integrates the MEGA Desktop App with the Dolphin file manager:
- Easily see and track your sync statuses.
- Send files and folders to MEGA.
- Share your synced files and folders with anyone by creating links.
- View files in MEGA's browser (webclient).

%prep
%setup -q

%build
%cmake
%cmake_build

%install
%cmake_install

%files
%license LICENCE.md
%{_libdir}/qt?/plugins/kf?/overlayicon/megasync-overlay-plugin.so
%{_libdir}/qt?/plugins/kf?/kfileitemaction/megasync-plugin.so
%{_datadir}/icons/hicolor/*/emblems/mega-dolphin-*.png

%changelog
