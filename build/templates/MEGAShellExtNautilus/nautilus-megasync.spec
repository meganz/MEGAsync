Name:       nautilus-megasync
Version:    EXT_VERSION
Release:	%(cat MEGA_BUILD_ID || echo "1").1
Summary:	MEGA Desktop App plugin for Nautilus
License:	LicenseRef-MEGA-Limited-Code-Licence
Url:		https://mega.io/desktop
Source0:	nautilus-megasync_%{version}.tar.gz
Vendor:		MEGA Limited
Packager:	MEGA Linux Team <linux@mega.io>

BuildRequires: nautilus-devel, cmake, gcc

Recommends: nautilus, megasync >= 5.3.0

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
# ask the user to restart Nautilus, which only loads extensions when it starts
echo "Please restart all running instances of Nautilus."
if [ -d /var/lib/update-notifier/user.d ] ; then
    cat > /var/lib/update-notifier/user.d/nautilus-megasync-restart-notify <<DATA
Name: Nautilus Restart Required
Priority: High
Terminal: False
Command: nautilus -q
DontShowAfterReboot: True
ButtonText: _Restart Nautilus
DisplayIf: pgrep -x nautilus -U \$(id -u) > /dev/null
OnlyAdminUsers: False
Description:
 The MEGA Desktop App extension requires Nautilus to be restarted to function properly.
DATA
fi

%postun
if [ $1 -eq 0 ] ; then
    echo "Please restart all running instances of Nautilus."
    rm -f /var/lib/update-notifier/user.d/nautilus-megasync-restart-notify
fi

%files
%license LICENCE.md
%{_libdir}/nautilus/extensions-*/libMEGAShellExtNautilus.so*
%{_datadir}/icons/hicolor/*/*/mega-*.icon
%{_datadir}/icons/hicolor/*/*/mega-*.png

%changelog
