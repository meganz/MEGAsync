#!/bin/bash

set -euo pipefail
IFS=$'\n\t'

cd ..

# get current version
QT_VERSION=`cat linux/qt6-mega/packaging/debian.changelog | head -1 | sed -e 's#[^(]*(\([^)]*\))[^)]*#\1#g'`
export QT_NAME=qt6-mega-$QT_VERSION
rm -rf $QT_NAME.tar.gz
rm -rf $QT_NAME

echo "Qt version: $QT_VERSION"

# create archive
cp -rv linux/qt6-mega/qt $QT_NAME
cp -rv patches/$QT_VERSION $QT_NAME/patches

tar cvaf $QT_NAME.tar.gz $QT_NAME
rm -rf $QT_NAME

# delete any previous archive
rm -fr linux/qt6-mega/packaging/qt6-mega_*.tar.gz
# transform arch name, to satisfy Debian requirements
mv $QT_NAME.tar.gz linux/qt6-mega/packaging/qt6-mega_$QT_VERSION.tar.gz
