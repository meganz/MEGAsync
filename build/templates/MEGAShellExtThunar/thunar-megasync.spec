Name:       thunar-megasync
Version:    EXT_VERSION
Release:	%(cat MEGA_BUILD_ID || echo "1").1
Summary:	MEGA Desktop App plugin for Thunar
License:	LicenseRef-MEGA-Limited-Code-Licence
Url:		https://mega.io/desktop
Source0:	thunar-megasync_%{version}.tar.gz
Vendor:		MEGA Limited
Packager:	MEGA Linux Team <linux@mega.io>

BuildRequires: cmake, gcc
# package names, not pkgconfig(thunarx-3): the build server checks them against installed packages
%if 0%{?suse_version}
BuildRequires: thunar-devel
%else
BuildRequires: Thunar-devel
%endif

Recommends: thunar, megasync >= 5.3.0

%description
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
# ask the user to restart Thunar, which only loads extensions when it starts
echo "Please restart all running instances of Thunar."
if [ -d /var/lib/update-notifier/user.d ] ; then
    cat > /var/lib/update-notifier/user.d/thunar-megasync-restart-notify <<DATA
Name: Thunar Restart Required
Priority: High
Terminal: False
Command: thunar -q
DontShowAfterReboot: True
ButtonText: _Restart Thunar
DisplayIf: pgrep -x thunar -U \$(id -u) > /dev/null
OnlyAdminUsers: False
Description:
 The MEGA Desktop App extension requires Thunar to be restarted to function properly.
DATA
fi

%postun
if [ $1 -eq 0 ] ; then
    echo "Please restart all running instances of Thunar."
    rm -f /var/lib/update-notifier/user.d/thunar-megasync-restart-notify
fi

%files
%license LICENCE.md
%{_libdir}/thunarx-3/libMEGAShellExtThunar.so

%changelog
