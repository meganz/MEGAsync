Name:		megasync
Version:	MEGASYNC_VERSION
Release:	%(cat MEGA_BUILD_ID || echo "1").1
Summary:	Get more control over your data
License:	Freeware
Group:		Applications/Others
Url:		https://mega.io/desktop
Source0:	megasync_%{version}.tar.gz
Vendor:		MEGA Limited
Packager:	MEGA Linux Team <linux@mega.io>

%if (0%{?rhel} == 9) || (0%{?rhel_version} == 900) || (0%{?centos_version} == 900)
# EL9 packages deploy their own Qt in /opt/megasync (see qt6-mega below). These
# libraries are private: do not advertise them as Provides, and do not require
# them from another package either, since nothing would provide them.
%global __provides_exclude_from ^/opt/megasync/.*$
%global __requires_exclude ^(lib(avcodec|avformat|avutil|swresample|swscale)|libQt6[[:alnum:]]+)\\.so\\.
%else
%global __requires_exclude ^lib(avcodec|avformat|avutil|swresample|swscale)\\.so\\.
%endif

BuildRequires: autoconf, autoconf-archive, automake, libtool, gcc-c++, pkgconf
BuildRequires: hicolor-icon-theme, zip, unzip, nasm, cmake, perl

Recommends: xdg-desktop-portal

Suggests: nautilus-megasync, dolphin-megasync, nemo-megasync, thunar-megasync

#OpenSUSE
%if 0%{?suse_version} || 0%{?sle_version}
    BuildRequires: lsb-release

# disabling post-build-checks that ocassionally prevent opensuse rpms from being generated
# plus it speeds up building process
#!BuildIgnore: post-build-checks
    BuildRequires: update-desktop-files
    BuildRequires: qt6-base-devel, qt6-base-private-devel, qt6-declarative-devel, qt6-svg-devel, qt6-linguist-devel, qt6-statemachine-devel
    Requires: qt6-imageformats
    BuildRequires: kernel-devel
%else
    BuildRequires: python3, kernel-headers
%endif

%if 0%{?suse_version} && 0%{?suse_version} <= 1500
    BuildRequires: gcc14-c++
%else
    BuildRequires: gcc-c++
%endif

# OpenSuse Leap 15.6 -> python311
# OpenSuse Leap 16.0 -> python313
# OpenSuse Leap 16.1 -> python313
# OpenSuse Tumbleweed -> python313
%if 0%{?sle_version} && 0%{?suse_version} < 1600
BuildRequires: python311
%endif
%if (0%{?sle_version} || 0%{?is_opensuse}) && 0%{?suse_version} >= 1600
BuildRequires: python313
%endif

#Fedora specific
%if 0%{?fedora}
    BuildRequires: desktop-file-utils
    BuildRequires: lsb_release

# allowing for rpaths (taken as invalid, as if they were not absolute paths when they are)
    %if 0%{?fedora_version} >= 35
        %define __brp_check_rpaths QA_RPATHS=0x0002 /usr/lib/rpm/check-rpaths
    %endif

    BuildRequires: qt6-qtbase-devel, qt6-qtbase-private-devel, qt6-qtdeclarative-devel, qt6-qtsvg-devel, qt6-qttools-devel, qt6-qtscxml-devel
    Requires: qt6-qtbase, qt6-qtdeclarative, qt6-qtimageformats, qt6-qtsvg, qt6-qtscxml

%endif

#centos/rhel/almalinux specific
%if (0%{?rhel} >= 9) || (0%{?rhel_version} >= 900) || (0%{?centos_version} >= 900)
    %define __brp_check_rpaths QA_RPATHS=$(( 0x0002|0x0008 )) /usr/lib/rpm/check-rpaths
%endif

#CentOS/RedHat/AlmaLinux
%if 0%{?centos_version} || 0%{?scientificlinux_version} || 0%{?rhel_version}
    BuildRequires: desktop-file-utils
    %if (0%{?rhel} == 9) || (0%{?rhel_version} == 900) || (0%{?centos_version} == 900)
        # The Qt6 shipped by EL9 is too old: build against the qt6-mega package
        # (Qt in /opt/mega) and deploy the Qt libraries with the application.
        BuildRequires: qt6-mega
    %else
        BuildRequires: qt6-qtbase-devel, qt6-qtbase-private-devel, qt6-qtdeclarative-devel, qt6-qtsvg-devel, qt6-qttools-devel, qt6-qtscxml-devel
        Requires: qt6-qtbase, qt6-qtdeclarative, qt6-qtimageformats, qt6-qtsvg, qt6-qtscxml
    %endif
%endif


### Specific buildable dependencies ###

%description
- Sync your entire MEGA Cloud or selected folders with your computer so your MEGA stays up to date with the changes you make to your data on your computer and vice versa.

- Back up your computer with MEGA to automatically copy data to MEGA in real time and eliminate the risk of accidental data loss.

- Easily add, sort, search for, prioritise, pause, and cancel your uploads and downloads using our transfer manager.

%prep
%setup -q

mega_build_id=`echo %{release} | sed "s/\.[^.]*$//" | sed "s/[^.]*\.//" | sed "s/[^0-9]//g"`
sed -i -E "s/VER_BUILD_ID([[:space:]]+)([0-9]*)/VER_BUILD_ID\1${mega_build_id}/g" src/MEGASync/control/Version.h

%if ( 0%{?fedora_version} && 0%{?fedora_version}<=42 ) || ( 0%{?centos_version} == 600 ) || ( 0%{?centos_version} == 800 ) || ( 0%{?sle_version} && 0%{?sle_version} <= 150600 )
    %define extradefines -DMEGASYNC_DEPRECATED_OS
%else
    %define extradefines %{nil}
%endif

%if (0%{?centos_version} && 0%{?centos_version} < 800) || (0%{?rhel} == 9) || (0%{?rhel_version} == 900) || (0%{?centos_version} == 900)
    %define qtinstall "-DDEPLOY_QT_LIBRARIES=ON"
    %define qtprefix "-DCMAKE_PREFIX_PATH=/opt/mega/"
%else
    %define qtinstall %{nil}
    %define qtprefix %{nil}
%endif

if [ -f /opt/vcpkg.tar.gz ]; then
    export VCPKG_DEFAULT_BINARY_CACHE=/opt/persistent/vcpkg_cache
    mkdir -p ${VCPKG_DEFAULT_BINARY_CACHE}
    tar xzf /opt/vcpkg.tar.gz
    vcpkg_root="-DVCPKG_ROOT=vcpkg"
fi

if [ -f /opt/cmake.tar.gz ]; then
    echo "8dc99be7ba94ad6e14256b049e396b40  /opt/cmake.tar.gz" | md5sum -c -
    tar xzf /opt/cmake.tar.gz
    ln -s cmake-*-Linux* cmake_inst
    export PATH="${PWD}/cmake_inst/bin:${PATH}"
fi

if [ -f /opt/mega/bin/qmake ]; then
    qtdefinitions="%{qtprefix} %{qtinstall}"
fi

if [ -n "%{extradefines}" ]; then
    export CXXFLAGS="%{extradefines} ${CXXFLAGS}"
fi

# OpenSuse Leap 15.6:
# Use gcc14 instead of default (gcc7)
# Python>=3.10 needed for VCPKG pkgconf
%if 0%{?suse_version} && 0%{?suse_version} <= 1500
    export CC=gcc-14
    export CXX=g++-14
    mkdir python311
    ln -sf /usr/bin/python3.11 python311/python3
    export PATH=$PWD/python311:$PATH
%endif

cmake --version
cmake ${vcpkg_root} \
      -DENABLE_DESKTOP_UPDATE_GEN=OFF \
      -DENABLE_DESIGN_TOKENS_IMPORTER=OFF \
      -DENABLE_DESKTOP_APP_TESTS=OFF \
      ${qtdefinitions} \
      -DCMAKE_VERBOSE_MAKEFILE=ON \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -S . \
      -B %{_builddir}/build_dir

%build

if [ -f /opt/cmake.tar.gz ]; then
    export PATH="${PWD}/cmake_inst/bin:${PATH}"
fi

cmake --build %{_builddir}/build_dir \
              %{?_smp_mflags}

%install

if [ -f /opt/cmake.tar.gz ]; then
    export PATH="${PWD}/cmake_inst/bin:${PATH}"
fi

cmake --install %{_builddir}/build_dir \
                --prefix %{buildroot}

%if (0%{?rhel} == 9) || (0%{?rhel_version} == 900) || (0%{?centos_version} == 900)
# rpm only generates dependencies from executable ELF files: make the deployed
# Qt libraries and plugins executable so their system libraries end up in Requires.
find %{buildroot}/opt/megasync -type f -name '*.so*' -exec chmod 0755 {} +
%endif

%if 0%{?suse_version}
    %suse_update_desktop_file -n -i %{name} Network System
%else
    desktop-file-install \
        --add-category="Network" \
        --dir %{buildroot}%{_datadir}/applications \
    %{buildroot}%{_datadir}/applications/%{name}.desktop
%endif

mkdir -p  %{buildroot}/etc/sysctl.d/
echo "fs.inotify.max_user_watches = 524288" > %{buildroot}/etc/sysctl.d/99-megasync-inotify-limit.conf

mkdir -p  %{buildroot}/etc/udev/rules.d/
echo "SUBSYSTEM==\"block\", ATTRS{idDevtype}==\"partition\"" > %{buildroot}/etc/udev/rules.d/99-megasync-udev.rules

mkdir -p  %{buildroot}%{_docdir}/%{name}
if command -v lsb_release >/dev/null 2>&1; then
    lsb_release -ds > %{buildroot}%{_docdir}/%{name}/distro
    lsb_release -rs > %{buildroot}%{_docdir}/%{name}/version
elif [ -r /etc/os-release ]; then
    . /etc/os-release
    if [ -n "${PRETTY_NAME}" ]; then
        echo "${PRETTY_NAME}" > %{buildroot}%{_docdir}/%{name}/distro
    else
        echo "${NAME} ${VERSION}" > %{buildroot}%{_docdir}/%{name}/distro
    fi
    echo "${VERSION_ID}" > %{buildroot}%{_docdir}/%{name}/version
else
    echo "Unknown" > %{buildroot}%{_docdir}/%{name}/distro
    echo "0"       > %{buildroot}%{_docdir}/%{name}/version
fi

%post
%if 0%{?suse_version} >= 1140
    %desktop_database_post
    %icon_theme_cache_post
%else
    /bin/touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :
    /bin/touch --no-create %{_datadir}/icons/ubuntu-mono-dark &>/dev/null || :
%endif


## Configure repository ##

%if 0%{?fedora}

    YUM_FILE="/etc/yum.repos.d/megasync.repo"
    cat > "$YUM_FILE" << DATA 
[MEGAsync]
name=MEGAsync
baseurl=https://mega.nz/linux/repo/Fedora_\$releasever/
gpgkey=https://mega.nz/linux/repo/Fedora_\$releasever/repodata/repomd.xml.key
gpgcheck=1
enabled=1
DATA

%endif

%if 0%{?rhel_version} || 0%{?centos_version} || 0%{?scientificlinux_version}


    %if 0%{?rhel_version} == 900 && 0%{?almalinux}
        %define reponame AlmaLinux_9
    %endif

    %if 0%{?rhel_version} == 1000 && 0%{?almalinux}
        %define reponame AlmaLinux_10
    %endif

    %if 0%{?centos_version} == 900 && ! 0%{?almalinux}
        %define reponame CentOS_Stream_9
    %endif
 
    %if 0%{?centos_version} == 1000 && ! 0%{?almalinux}
        %define reponame CentOS_Stream_10
    %endif

    YUM_FILE="/etc/yum.repos.d/megasync.repo"
    cat > "$YUM_FILE" << DATA
[MEGAsync]
name=MEGAsync
baseurl=https://mega.nz/linux/repo/%{reponame}/
gpgkey=https://mega.nz/linux/repo/%{reponame}/repodata/repomd.xml.key
gpgcheck=1
enabled=1
DATA

%endif

%if 0%{?sle_version} || 0%{?suse_version}
    %if 0%{?sle_version} == 160000
        %define reponame openSUSE_Leap_16.0
    %endif

    %if 0%{?sle_version} == 160100
        %define reponame openSUSE_Leap_16.1
    %endif

    %if 0%{?sle_version} == 150500
        %define reponame openSUSE_Leap_15.5
    %endif

    %if 0%{?sle_version} == 150600
        %define reponame openSUSE_Leap_15.6
    %endif

    %if 0%{?sle_version} == 0 && 0%{?suse_version} >= 1550
        %define reponame openSUSE_Tumbleweed
    %endif

    %if 0%{?suse_version} == 1320
        %define reponame openSUSE_13.2
    %endif

    %if 0%{?suse_version} == 1310
        %define reponame openSUSE_13.1
    %endif

    %if 0%{?suse_version} == 1230
        %define reponame openSUSE_12.3
    %endif
    %if 0%{?suse_version} == 1220
        %define reponame openSUSE_12.2
    %endif

    if [ -d "/etc/zypp/repos.d/" ]; then
        ZYPP_FILE="/etc/zypp/repos.d/megasync.repo"
        cat > "$ZYPP_FILE" << DATA
[MEGAsync]
name=MEGAsync
type=rpm-md
baseurl=https://mega.nz/linux/repo/%{reponame}/
gpgcheck=1
autorefresh=1
gpgkey=https://mega.nz/linux/repo/%{reponame}/repodata/repomd.xml.key
enabled=1
DATA
    fi

%endif

### include public signing key #####
# Install new key if it's not present
# Notice, for openSuse, postinst is checked (and therefore executed) when creating the rpm
# we need to ensure no command results in fail (returns !=0)

# Remove old key if present.
if (rpm -q gpg-pubkey-7f068e5d-563dc081 &> /dev/null); then
    mv /var/lib/rpm/.rpm.lock /var/lib/rpm/.rpm.lock_moved || : #to allow key management.
    %if 0%{?suse_version}
        #Key management would fail due to lock in /var/lib/rpm/Packages. We create a copy
        cp /var/lib/rpm/Packages{,_moved}
        mv /var/lib/rpm/Packages{_moved,}
    %endif
    rpm -e gpg-pubkey-7f068e5d-563dc081
    mv /var/lib/rpm/.rpm.lock_moved /var/lib/rpm/.rpm.lock || : #take it back
fi

rpm -q gpg-pubkey-7094a482-61ded129 > /dev/null 2>&1 || KEY_NOT_FOUND=1

if [ ! -z "$KEY_NOT_FOUND" ]; then

    KEYFILE=$(mktemp /tmp/megasync.XXXXXX || :)
    if [ -n "$KEYFILE" ]; then

            cat > "$KEYFILE" <<KEY || :
-----BEGIN PGP PUBLIC KEY BLOCK-----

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
sAdVa6xer/c=
=F8S0
-----END PGP PUBLIC KEY BLOCK-----
KEY

        mv /var/lib/rpm/.rpm.lock /var/lib/rpm/.rpm.lock_moved || : #to allow rpm import within postinst

        %if 0%{?suse_version}
            #Key import would hang and fail due to lock in /var/lib/rpm/Packages. We create a copy
            cp /var/lib/rpm/Packages{,_moved}
            mv /var/lib/rpm/Packages{_moved,}
        %endif

        rpm --import "$KEYFILE" 2>&1 || FAILED_IMPORT=1

        mv /var/lib/rpm/.rpm.lock_moved /var/lib/rpm/.rpm.lock || : #take it back

        rm $KEYFILE || :
    fi
fi

sysctl -p /etc/sysctl.d/99-megasync-inotify-limit.conf || true

### END of POSTINST


%preun
if [ "$1" == "1" ]; then
    killall -s SIGUSR1 megasync 2> /dev/null || true
    killall mega-desktop-app-gfxworker 2> /dev/null || true
else
    killall megasync 2> /dev/null || true
    killall mega-desktop-app-gfxworker 2> /dev/null || true
    username=$SUDO_USER 2> /dev/null || true
    # Check if the variable is empty (e.g. if the script is not executed with sudo)
    [ -z "$username" ] && username=$(whoami) 2> /dev/null || true
    su -c 'timeout 1 megasync --send-uninstall-event' $username 2> /dev/null || true
fi
sleep 2


%postun
%if 0%{?suse_version} >= 1140
    %desktop_database_postun
    %icon_theme_cache_postun
%else
    if [ $1 -eq 0 ] ; then
        /bin/touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :
        /bin/touch --no-create %{_datadir}/icons/ubuntu-mono-dark &>/dev/null || :
        /usr/bin/gtk-update-icon-cache %{_datadir}/icons/* &>/dev/null || :
    fi
%endif


%posttrans
%if 0%{?fedora} || 0%{?rhel_version} || 0%{?centos_version} || 0%{?scientificlinux_version}
    /bin/touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :
    /bin/touch --no-create %{_datadir}/icons/ubuntu-mono-dark &>/dev/null || :
    /usr/bin/gtk-update-icon-cache %{_datadir}/icons/* &>/dev/null || :
%endif
# to restore dormant MEGAsync upon updates
killall -s SIGUSR2 megasync 2> /dev/null || true


%clean
%{?buildroot:%__rm -rf "%{buildroot}"}


%files
%defattr(-,root,root)
%{_bindir}/%{name}
%{_bindir}/mega-desktop-app-gfxworker
%{_datadir}/applications/megasync.desktop
%{_datadir}/metainfo/nz.mega.megasync.metainfo.xml
%{_datadir}/icons/hicolor/*/*/mega.png
%{_datadir}/icons/hicolor/*/*/*
%{_datadir}/icons/*/*/*/*
%{_datadir}/megasync
%{_datadir}/megasync/resources
%{_datadir}/megasync/resources/*.rcc
%{_docdir}/megasync
%{_docdir}/megasync/*
/etc/sysctl.d/99-megasync-inotify-limit.conf
/etc/udev/rules.d/99-megasync-udev.rules
/opt/*

%changelog
