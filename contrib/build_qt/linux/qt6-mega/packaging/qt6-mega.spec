Name:		qt6-mega
Version:	6.8.4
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
# objcopy/strip/readelf drive the manual "-dbg" symbol split in %%install
BuildRequires: binutils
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

# OpenGL / EGL / GBM: build_minimum.sh configures with -egl, and picks
# -opengl desktop or es2 by build architecture (see build_minimum.sh), so
# both the desktop GL and GLES devel packages are needed on every arch.
%if 0%{?is_opensuse} || 0%{?suse_version}
BuildRequires: Mesa-libGL-devel, Mesa-libEGL-devel, Mesa-libgbm-devel, Mesa-libGLESv2-devel
%else
BuildRequires: mesa-libGL-devel, mesa-libEGL-devel, mesa-libgbm-devel
# GLES devel package name differs on el9 (AlmaLinux 9, CentOS Stream 9, RHEL 9):
# mesa dropped mesa-libGLES-devel there and the GLES2 headers + glesv2.pc +
# libGLESv2.so moved into libglvnd-devel. Fedora, el8 and el10 still ship
# mesa-libGLES-devel. Detect el9 via the distro-provided %%rhel macro (set by the
# *-release package, so present regardless of the build pipeline), with the
# pipeline-injected rhel_version/centos_version as fallbacks.
%if 0%{?rhel} == 9 || 0%{?rhel_version} == 900 || 0%{?centos_version} == 900
BuildRequires: libglvnd-devel
%else
BuildRequires: mesa-libGLES-devel
%endif
%endif

# Vulkan headers: build_minimum.sh does not pass -skip-vulkan, so Qt probes
# for and optionally builds the Vulkan RHI backend (same package name on
# Fedora/RHEL and openSUSE).
BuildRequires: vulkan-headers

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

# Downstream consumers (e.g. the SDK build) link against Qt6Gui, whose
# CMake config re-checks the same GL/EGL/GLESv2/Vulkan/XKB/Wayland
# dependencies Qt itself was built with, so pull the same devel packages
# in for anyone installing qt6-mega to build against it.
%if 0%{?is_opensuse} || 0%{?suse_version}
Requires: Mesa-libGL-devel, Mesa-libEGL-devel, Mesa-libGLESv2-devel
%else
Requires: mesa-libGL-devel, mesa-libEGL-devel
# el9 ships the GLES devel files in libglvnd-devel (see BuildRequires above).
%if 0%{?rhel} == 9 || 0%{?rhel_version} == 900 || 0%{?centos_version} == 900
Requires: libglvnd-devel
%else
Requires: mesa-libGLES-devel
%endif
%endif
Requires: vulkan-headers
Requires: libxkbcommon-devel, libxkbcommon-x11-devel
Requires: wayland-devel, wayland-protocols-devel

%description
Qt6.8 LTS

%package dbg
Summary:	Debug symbols for %{name}
Group:		Development/Debug
Requires:	%{name} = %{version}-%{release}
AutoReqProv:	no
%description dbg
Detached debug symbols for %{name}. Install alongside %{name} to get
symbolised backtraces and source-level debugging of the Qt libraries and
plugins under /opt/mega.

%prep

%setup -q

# Produce a classic single "-dbg" symbol package (the Debian dbg-style, matching
# the .deb side's "dh_strip --dbg-package=qt6-mega-dbg") instead of rpm's split
# -debuginfo/-debugsource packages. Turn rpm's automatic debuginfo machinery
# off...
%global debug_package %{nil}
# ...and neutralise the brp strip pass so it cannot re-strip the binaries or
# destroy the detached .debug files. We strip the shipped binaries and split
# their symbols out by hand in %%install (see the objcopy loop there).
%global __strip /bin/true

%build

bash -x ./build_minimum.sh -j $(nproc)
echo "[Paths]" > target/opt/mega/bin/qt.conf
echo "Prefix=/opt/mega" >> target/opt/mega/bin/qt.conf

%install

for i in `find target/ -maxdepth 1 -mindepth 1`; do
cp -rP ${i} $RPM_BUILD_ROOT/$(dirname ${i/target\///})
done

# --- Detach debug symbols into the "-dbg" package -------------------------
# rpm's automatic debuginfo is disabled (see %%global debug_package above), so
# split the symbols out by hand: for every ELF executable/shared object under
# /opt/mega that still carries debug info, copy the debug info to
# /usr/lib/debug/<path>.debug, strip the shipped file, and embed a
# .gnu_debuglink so gdb can locate the symbols. The .debug tree is claimed by
# the "%files dbg" section below. (find -type f skips the .so symlinks.)
cd "$RPM_BUILD_ROOT"
find opt/mega -type f | while read -r f; do
    # ELF executables / shared objects only (skip .o, .a, scripts, data)...
    readelf -h "$f" 2>/dev/null | grep -qE 'Type:[[:space:]]+(EXEC|DYN)' || continue
    # ...that still carry debug info.
    readelf -S "$f" 2>/dev/null | grep -q '\.debug_info' || continue
    dbg="usr/lib/debug/${f}.debug"
    mkdir -p "$(dirname "$dbg")"
    objcopy --only-keep-debug "$f" "$dbg"
    strip --strip-unneeded "$f"
    objcopy --add-gnu-debuglink="$dbg" "$f"
    chmod 0644 "$dbg"
done
cd - >/dev/null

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

%files dbg
%defattr(-,root,root)
/usr/lib/debug

%changelog
