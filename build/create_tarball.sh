#!/bin/bash

##
 # @file build/create_tarball.sh
 # @brief Generates MEGAsync and extensions tarballs
 #
 # (c) 2013-2014 by Mega Limited, Auckland, New Zealand
 #
 # This file is part of the MEGA SDK - Client Access Engine.
 #
 # Applications using the MEGA API must present a valid application key
 # and comply with the the rules set forth in the Terms of Service.
 #
 # The MEGA SDK is distributed in the hope that it will be useful,
 # but WITHOUT ANY WARRANTY; without even the implied warranty of
 # MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 #
 # @copyright Simplified (2-clause) BSD License.
 #
 # You should have received a copy of the license along with this
 # program.
##

set -euo pipefail
IFS=$'\n\t'

# get current version
MEGASYNC_VERSION=`grep -Po '#define VER_PRODUCTVERSION_STR[[:space:]]*"\K.*(?=\.)' ../src/MEGASync/control/Version.h`
export MEGASYNC_NAME=megasync-$MEGASYNC_VERSION
rm -rf $MEGASYNC_NAME.tar.gz
rm -rf $MEGASYNC_NAME

echo "MEGAsync version: $MEGASYNC_VERSION"

# delete previously generated files
rm -fr MEGAsync/MEGAsync/megasync*.dsc

# fix version number in template files and copy to appropriate directories
sed -e "s/MEGASYNC_VERSION/$MEGASYNC_VERSION/g" templates/MEGAsync/megasync.spec | sed "s#^ *##g" > MEGAsync/MEGAsync/megasync.spec
sed -e "s/MEGASYNC_VERSION/$MEGASYNC_VERSION/g" templates/MEGAsync/megasync.dsc > MEGAsync/MEGAsync/megasync.dsc
sed -e "s/MEGASYNC_VERSION/$MEGASYNC_VERSION/g" templates/MEGAsync/PKGBUILD > MEGAsync/MEGAsync/PKGBUILD
for dscFile in `find templates/MEGAsync/ -name megasync-xUbuntu_* -o -name megasync-Debian_* -o -name megasync-Raspbian_*`; do
    sed -e "s/MEGASYNC_VERSION/$MEGASYNC_VERSION/g" "${dscFile}" > MEGAsync/MEGAsync/`basename ${dscFile}`
done

#include license as copyright file
echo "Format: http://www.debian.org/doc/packaging-manuals/copyright-format/1.0/" > MEGAsync/MEGAsync/debian.copyright
echo "Upstream-Name: megasync" >> MEGAsync/MEGAsync/debian.copyright
echo "Upstream-Contact: <support@mega.io>" >> MEGAsync/MEGAsync/debian.copyright
echo "Source: https://github.com/meganz/MEGAsync" >> MEGAsync/MEGAsync/debian.copyright
echo "Files: *" >> MEGAsync/MEGAsync/debian.copyright
echo "Copyright: 2026, Mega Limited" >> MEGAsync/MEGAsync/debian.copyright
echo -n "License:" >> MEGAsync/MEGAsync/debian.copyright # Some software (e.g: gnome-software) would only recognized these licenses: http://spdx.org/licenses/
cat ../LICENCE.md | sed 's#^\s*$#\.#g' | sed 's#^# #' >> MEGAsync/MEGAsync/debian.copyright

# read the last generated ChangeLog version
version_file="version"

if [ -s "$version_file" ]; then
    last_version=$(cat "$version_file")
else
    last_version="none"
fi

if [ "$last_version" != "$MEGASYNC_VERSION" ]; then
    # add RPM ChangeLog entry
    changelog="MEGAsync/MEGAsync/megasync.changes"
    changelogold="MEGAsync/MEGAsync/megasync.changes.old"
    if [ -f $changelog ]; then
        mv $changelog $changelogold
    fi
    ./generate_rpm_changelog_entry.sh ../src/MEGASync/control/Version.h > $changelog
    if [ -f $changelogold ]; then
        cat $changelogold >> $changelog
        rm $changelogold
    fi

    # add DEB ChangeLog entry
    changelog="MEGAsync/MEGAsync/debian.changelog"
    changelogold="MEGAsync/MEGAsync/debian.changelog.old"
    if [ -f $changelog ]; then
        mv $changelog $changelogold
    fi
    ./generate_deb_changelog_entry.sh $MEGASYNC_VERSION ../src/MEGASync/control/Version.h > $changelog
    if [ -f $changelogold ]; then
        cat $changelogold >> $changelog
        rm $changelogold
    fi

    # update version file
    echo $MEGASYNC_VERSION > $version_file
fi

# create archive
mkdir $MEGASYNC_NAME
ln -s ../MEGAsync/MEGAsync/megasync.spec $MEGASYNC_NAME/megasync.spec
ln -s ../MEGAsync/MEGAsync/debian.postinst $MEGASYNC_NAME/debian.postinst
ln -s ../MEGAsync/MEGAsync/debian.prerm $MEGASYNC_NAME/debian.prerm
ln -s ../MEGAsync/MEGAsync/debian.postrm $MEGASYNC_NAME/debian.postrm
ln -s ../MEGAsync/MEGAsync/debian.copyright $MEGASYNC_NAME/debian.copyright
ln -s ../../CMakeLists.txt $MEGASYNC_NAME/CMakeLists.txt
ln -s ../../vcpkg.json $MEGASYNC_NAME/vcpkg.json
ln -s ../../cmake $MEGASYNC_NAME/
mkdir $MEGASYNC_NAME/src
ln -s ../../../src/CMakeLists.txt $MEGASYNC_NAME/src/CMakeLists.txt
ln -s ../../../src/MEGASync $MEGASYNC_NAME/src/

tar czfh $MEGASYNC_NAME.tar.gz --exclude-vcs $MEGASYNC_NAME
rm -rf $MEGASYNC_NAME

# delete any previous archive
rm -fr MEGAsync/MEGAsync/megasync_*.tar.gz
# transform arch name, to satisfy Debian requirements
mv $MEGASYNC_NAME.tar.gz MEGAsync/MEGAsync/megasync_$MEGASYNC_VERSION.tar.gz

#get md5sum and replace in PKGBUILD
MD5SUM=`md5sum MEGAsync/MEGAsync/megasync_$MEGASYNC_VERSION.tar.gz | awk '{print $1}'`
sed "s/MD5SUM/$MD5SUM/g"  -i MEGAsync/MEGAsync/PKGBUILD



#
# File manager extensions
#

# Generate the packaging files and the source tarball of a file manager extension.
#   $1: name of its directory in ../src, MEGAsync and templates (e.g. MEGAShellExtNautilus)
#   $2: name of its package (e.g. nautilus-megasync)
# The version is the one of the last entry of its Debian changelog, which is the only changelog
# written by hand.
create_extension_tarball() {
    local ext_dir=$1 package=$2
    local src=../src/$ext_dir out=MEGAsync/$ext_dir templates=templates/$ext_dir
    local version archive f sha256sum

    version=`head -1 $out/debian.changelog | sed -e 's#[^(]*(\([^)]*\))[^)]*#\1#g'`
    archive=$package-$version

    # delete previously generated files
    rm -rf $archive $out/$package*.dsc $out/${package}_*.tar.gz

    # fix version number in template files and copy to appropriate directories
    sed -e "s/EXT_VERSION/$version/g" $templates/$package.spec > $out/$package.spec
    # The build server reads the build dependencies from the .dsc. With several of them it takes
    # <package>*<distribution>*.dsc when there is one, otherwise <package>.dsc
    if ls $templates/$package-*.dsc > /dev/null 2>&1; then
        for dsc in $templates/$package.dsc $templates/$package-*.dsc; do
            sed -e "s/EXT_VERSION/$version/g" $dsc > $out/$(basename $dsc)
        done
    else
        sed -e "s/EXT_VERSION/$version/g" $templates/$package.dsc > $out/${package}_$version.dsc
    fi
    sed -e "s/EXT_VERSION/$version/g" $templates/PKGBUILD > $out/PKGBUILD

    # the RPM changelog is appended to the %changelog section that ends the spec file,
    # the Arch one is a file next to the PKGBUILD
    ./generate_rpm_changelog_from_deb_changelog.sh $out/debian.changelog | tee $out/$package.changelog >> $out/$package.spec

    # same copyright file as the app, with a separate "Files" paragraph and a licence short name
    # without spaces, as the format requires
    sed -e "s/^Upstream-Name: megasync$/Upstream-Name: $package/" \
        -e 's/^Files: \*$/\nFiles: */' \
        -e 's/^License: # \(MEGA LIMITED CODE LICENCE\)$/License: MEGA-Limited-Code-Licence\n \1/' \
        MEGAsync/MEGAsync/debian.copyright > $out/debian.copyright

    # create archive
    mkdir $archive
    ln -s ../$out/$package.spec $archive/$package.spec
    # the licence, installed by the RPM and Arch packages
    ln -s ../../LICENCE.md $archive/LICENCE.md
    # all the sources of the extension, so that a new file cannot be left out
    for f in $src/*.c $src/*.cpp $src/*.h $src/*.json $src/CMakeLists.txt $src/data; do
        if [ -e $f ]; then
            ln -s ../$f $archive/$(basename $f)
        fi
    done
    tar -chf $out/${package}_$version.tar.gz -I "gzip -9" $archive
    rm -rf $archive

    # get the checksum of the archive and replace it in PKGBUILD
    sha256sum=`sha256sum $out/${package}_$version.tar.gz | awk '{print $1}'`
    sed "s/SHA256SUM/$sha256sum/g" -i $out/PKGBUILD
}

create_extension_tarball MEGAShellExtNautilus nautilus-megasync
create_extension_tarball MEGAShellExtNemo nemo-megasync
create_extension_tarball MEGAShellExtThunar thunar-megasync
create_extension_tarball MEGAShellExtDolphin dolphin-megasync
