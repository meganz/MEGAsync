Name:       thunar-megasync
Version:    EXT_VERSION
Release:    %(cat MEGA_BUILD_ID 2>/dev/null || echo "1").1
Summary:    MEGA Desktop App plugin for Thunar
License:    LicenseRef-MEGA-Limited-Code-Licence
Url:        https://mega.io/desktop
Source0:    thunar-megasync_%{version}.tar.gz
Vendor:     MEGA Limited
Packager:   MEGA Linux Team <linux@mega.io>

BuildRequires: cmake, gcc
# package names, not pkgconfig(thunarx-3): the build server checks them against installed packages
%if 0%{?suse_version}
BuildRequires: thunar-devel
%else
BuildRequires: Thunar-devel
%endif

Recommends: thunar, megasync >= 5.3.0

%description
Integrates the MEGA Desktop App with the Thunar file manager:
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

%post
# Thunar only loads extensions when it starts
echo "Please restart all running instances of Thunar."

%postun
if [ $1 -eq 0 ] ; then
    echo "Please restart all running instances of Thunar."
fi

%files
%license LICENCE.md
%{_libdir}/thunarx-3/libMEGAShellExtThunar.so

%changelog
