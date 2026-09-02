Name:		qt6-mega
Version:	6.8.3
Release:	%(cat MEGA_BUILD_ID || echo "1").1
Summary:	Qt6.8 LTS
License:	LGPL-3.0-only
Group:		Applications/Others
Url:		https://mega.io/desktop
Source0:	qt6-mega_%{version}.tar.gz
Vendor:		Qt Company
Packager:	MEGA Linux Team <linux@mega.io>

BuildRequires: gcc-c++, make, perl, autoconf, automake, libtool, unzip
BuildRequires: cmake
BuildRequires: python3
BuildRequires: libzstd-devel
BuildRequires: fontconfig-devel, freetype-devel
BuildRequires: glib2-devel, harfbuzz-devel, libicu-devel, pcre2-devel
BuildRequires: libpng-devel, libjpeg-turbo-devel, double-conversion-devel
BuildRequires: libdrm-devel
# XCB platform plugin: build_minimum.sh configures with -xcb, which hard-fails
# if any of the xcb-util libraries are missing (Qt does not bundle them).
BuildRequires: libxcb-devel, libX11-devel, libXext-devel, libXfixes-devel, libXi-devel, libXrender-devel
BuildRequires: xcb-util-devel, xcb-util-image-devel, xcb-util-keysyms-devel, xcb-util-wm-devel, xcb-util-renderutil-devel, xcb-util-cursor-devel
BuildRequires: libxkbcommon-devel, libxkbcommon-x11-devel
# Wayland platform plugin
BuildRequires: wayland-devel, wayland-protocols-devel

# Ninja generator (package name differs across distros)
%if 0%{?is_opensuse} || 0%{?suse_version}
BuildRequires: ninja
%else
BuildRequires: ninja-build
%endif

# SSL
%if 0%{?is_opensuse} || 0%{?suse_version}
BuildRequires: libopenssl-devel
%else
BuildRequires: openssl-devel
%endif

# OpenGL / EGL / GBM: build_minimum.sh configures with -egl -opengl desktop
%if 0%{?is_opensuse} || 0%{?suse_version}
BuildRequires: Mesa-libGL-devel, Mesa-libEGL-devel, Mesa-libgbm-devel
%else
BuildRequires: mesa-libGL-devel, mesa-libEGL-devel, mesa-libgbm-devel
%endif

# D-Bus
%if 0%{?is_opensuse} || 0%{?suse_version}
BuildRequires: dbus-1-devel
%else
BuildRequires: dbus-devel
%endif

%if 0%{?fedora_version}>=21 || 0%{?suse_version} > 1310
BuildRequires: extra-cmake-modules
%endif

# The xcb platform plugin dlopen()s libxcb-cursor at runtime, which the
# automatic ELF dependency scan cannot detect.
%if 0%{?is_opensuse} || 0%{?suse_version}
Requires: libxcb-cursor0
%else
Requires: xcb-util-cursor
%endif

%description
Qt6.8 LTS

%prep

%setup -q

# Do not build a debug (debuginfo/debugsource) subpackage.
%global debug_package %{nil}

# qmake/qmake6, qtpaths/qtpaths6 and qtdiag/qtdiag6 are byte-identical copies, so
# each pair shares one build-id and rpm's .build-id symlink creation fails with
# "Duplicate build-ids". Those symlinks are pointless for a /opt package; disable.
%global _build_id_links none

%build

bash -x ./build_minimum.sh -j $(nproc)
echo "[Paths]" > target/opt/mega/bin/qt.conf
echo "Prefix=/opt/mega" >> target/opt/mega/bin/qt.conf

%install

for i in `find target/ -maxdepth 1 -mindepth 1`; do
cp -rP ${i} $RPM_BUILD_ROOT/$(dirname ${i/target\///})
done

# ExtraFiles.list is normally produced by the external build pipeline and
# consumed by "%%files -f" below; the real payload is the inline /opt entry.
# On a standalone build the file may be missing or empty. Some rpm versions
# tolerate an empty -f manifest, but Fedora's rejects it ("Empty %%files file").
# When the pipeline did not populate it, seed a no-op default-attribute directive
# so the manifest is never empty and never adds or duplicates a packaged file.
if [ ! -s %{_topdir}/ExtraFiles.list ]; then
    echo '%%defattr(-,root,root)' > %{_topdir}/ExtraFiles.list
fi

%post

%clean
%{?buildroot:%__rm -rf "%{buildroot}"}

%files -f %{_topdir}/ExtraFiles.list
/opt
%defattr(-,root,root)

%changelog
