Name:       nemo-megasync
Version:    EXT_VERSION
Release:	%(cat MEGA_BUILD_ID || echo "1").1
Summary:	MEGA Desktop App plugin for Nemo
License:	LicenseRef-MEGA-Limited-Code-Licence
Url:		https://mega.io/desktop
Source0:	nemo-megasync_%{version}.tar.gz
Vendor:		MEGA Limited
Packager:	MEGA Linux Team <linux@mega.io>

BuildRequires: nemo-devel, cmake, gcc

Recommends: nemo, megasync >= 5.3.0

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

# the icon cache is refreshed by the file triggers of the distributions

%post
# ask the user to restart Nemo, which only loads extensions when it starts
echo "Please restart all running instances of Nemo."
if [ -d /var/lib/update-notifier/user.d ] ; then
    cat > /var/lib/update-notifier/user.d/nemo-megasync-restart-notify <<DATA
Name: Nemo Restart Required
Priority: High
Terminal: False
Command: nemo -q
DontShowAfterReboot: True
ButtonText: _Restart Nemo
DisplayIf: pgrep -x nemo -U \$(id -u) > /dev/null
OnlyAdminUsers: False
Description:
 The MEGA Desktop App extension requires Nemo to be restarted to function properly.
DATA
fi

%postun
if [ $1 -eq 0 ] ; then
    echo "Please restart all running instances of Nemo."
    rm -f /var/lib/update-notifier/user.d/nemo-megasync-restart-notify
fi

%files
%license LICENCE.md
%{_libdir}/nemo/extensions-3.0/libMEGAShellExtNemo.so*
%{_datadir}/icons/hicolor/*/*/mega-*.icon
%{_datadir}/icons/hicolor/*/*/mega-*.png

%changelog
