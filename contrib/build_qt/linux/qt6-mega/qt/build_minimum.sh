#!/bin/sh
set -e

jflag=
jval=1
rebuild=0
download_only=0

while getopts 'j:df' OPTION
do
  case $OPTION in
  j)
      jflag=1
      jval="$OPTARG"
      ;;
  f)
      fake=1
      ;;
  d)
      download_only=1
      ;;
  ?)
      printf "Usage: %s: [-j concurrency_level] (hint: your cores + 20%%) [-B] [-d]\n" $(basename $0) >&2
      exit 2
      ;;
  esac
done
shift $(($OPTIND - 1))

if [ "$jflag" ]
then
  if [ "$jval" ]
  then
    printf "Option -j specified (%d)\n" $jval
  fi
fi

cd `dirname $0`
ENV_ROOT=`pwd`
. ./env.source

echo "#### Qt build ####"

# Download a URL to a file, resuming partial transfers. Size guard: if the
# local file already matches the remote Content-Length it is left untouched,
# because curl -C - on a complete file issues a range request that the server
# answers with 416 and -f would turn that into a build failure.
download() {
  url="$1"
  out="$2"
  if [ -f "$out" ]; then
    remote_size=`curl -fsSLI "$url" 2>/dev/null | awk 'BEGIN{IGNORECASE=1} /^content-length:/ {len=$2} END{gsub(/\r/,"",len); print len}'`
    local_size=`wc -c < "$out"`
    if [ -n "$remote_size" ] && [ "$remote_size" = "$local_size" ]; then
      echo "Already downloaded ($local_size bytes), skipping: $out"
      return 0
    fi
  fi
  curl -fsSL --retry 3 -C - "$url" -o "$out"
}

ver=6.8.4
mainver=`echo $ver | awk -F"." '{print $1"."$2}'`
SRC_ARCHIVE="qt-everywhere-opensource-src-$ver.tar.xz"

# Download Qt package (from official_releases, or from archive once Qt has
# moved this version there)
download "https://download.qt.io/official_releases/qt/$mainver/$ver/single/$SRC_ARCHIVE" "$SRC_ARCHIVE" \
  || download "https://download.qt.io/archive/qt/$mainver/$ver/single/$SRC_ARCHIVE" "$SRC_ARCHIVE"

# Verify checksum
[ $download_only -eq 1 ] && exit 0
echo "CHECKSUM ... "
if ! echo 1da37a32a583e7856d6fc13357c8ff6ad3ef7b877b8d276713b85026426d5246 "$SRC_ARCHIVE" | sha256sum -c -
then
exit 1
fi

# Extract sources
echo "EXTRACT SOURCES ... "
[ -d src ] && rm -r src;
mkdir -p src && tar xf "$SRC_ARCHIVE" -C src --strip-components=1 && rm "$SRC_ARCHIVE"

# Apply patches from the shared contrib/build_qt/patches/<ver>/<submodule>/
# directory -- the same local patch set macOS's build-qt.sh and Windows'
# build-qt.ps1 use -- instead of downloading each CVE fix individually from
# download.qt.io. Patches committed to this repo don't need the runtime
# integrity check a live download does, and one shared set keeps the three
# build scripts from drifting out of sync with each other. See
# contrib/build_qt/patches/readme.md for the "<order>.<os>.<name>" naming
# convention ("all" or "linux" apply here; "win"/"macx"-tagged ones don't).
#
# Some CVEs published for 6.8 have no patch here at all: see the detailed,
# hand-verified notes in build-qt.ps1 (Windows) for why -- e.g. the
# qtconnectivity fixes (CVE-2025-23050, CVE-2026-13326) don't apply because
# qtconnectivity is -skip'd below (same on every platform), and a few
# qtbase/qt5compat CVEs turned out to already be fixed in 6.8.4's actual
# source, or are for a module that isn't built.
echo "APPLY PATCHES ... "
# A local ./patches next to this script (e.g. for a one-off override) takes
# priority; otherwise fall back to the shared directory.
PATCHES_DIR="./patches"
if [ ! -d "$PATCHES_DIR" ]; then
  PATCHES_DIR="$ENV_ROOT/../../../patches/$ver"
fi
if [ -d "$PATCHES_DIR" ]; then
  for submodule_dir in "$PATCHES_DIR"/*/; do
    [ -d "$submodule_dir" ] || continue
    submodule=`basename "$submodule_dir"`
    for p in `find "$submodule_dir" -maxdepth 1 -type f -regextype posix-extended -regex '.*/[0-9]{2}\.(all|linux)\..*' | sort`; do
      echo "Applying patch: $p"
      if ! patch -f --verbose -p1 -d "src/$submodule" < "$p" ; then
        echo "Applying patch: $p failed" >&2
        exit 1
      fi
    done
  done
fi

# Build
echo "BUILD ... "
mkdir -p build && cd build
# Drop cached configure state so feature changes (e.g. -force-debug-info) always
# take effect. Qt caches feature values in CMakeCache.txt and does not reliably
# re-force them on an in-place reconfigure, which silently keeps the old value.
[ -f config.cache ] && rm config.cache;
[ -f CMakeCache.txt ] && rm -rf CMakeCache.txt CMakeFiles;

# GCC 14 and 15 with LTO (-ltcg) emit a false-positive -Wfree-nonheap-object in
# qlocale.cpp: the Q_CONSTINIT static c_locale keeps refcount 1, so its
# QSharedDataPointer destructor never actually calls delete, but after cross-TU
# inlining the optimizer can't prove that. Demote it to a warning on the
# affected GCC versions only, so -Werror builds (e.g. Flatpak/RPM flags) don't
# abort. Leave other compilers/versions untouched.
CXX_BIN="${CXX:-g++}"
if "$CXX_BIN" --version 2>/dev/null | grep -qi 'free software foundation'; then
  gcc_major=`"$CXX_BIN" -dumpversion 2>/dev/null | cut -d. -f1`
  case "$gcc_major" in
    14|15)
      echo "GCC $gcc_major detected: demoting -Wfree-nonheap-object (known LTO false positive)"
      export CXXFLAGS="${CXXFLAGS} -Wno-error=free-nonheap-object"
      ;;
  esac
fi

# OpenGL backend by architecture. On x86 we link desktop GL. On ARM the GPU
# drivers typically expose only OpenGL ES, and desktop GL there falls back to
# software (llvmpipe), so prefer GLES for hardware acceleration. Qt's dynamic
# GL is Windows-only, so this is a build-time choice. -egl (kept below) is
# required for the GLES/EGL path.
case "`uname -m`" in
  aarch64|arm64|armv6*|armv7l|armv7*|armv8*|armhf)
    OPENGL_OPT=es2
    ;;
  *)
    OPENGL_OPT=desktop
    ;;
esac
echo "OpenGL backend: -opengl $OPENGL_OPT (`uname -m`)"

# Qt Quick 3D does not build for ARMv6 (Raspbian armhf): its bundled OpenXR
# loader has no ABI string for that architecture and stops with
# '#error "No architecture string known!"'. Skip it there, together with the
# other modules the app does not need: Qt Quick Effect Maker (a design tool),
# Qt Language Server (only used by qmlls) and Qt Quick Timeline. The other
# architectures keep building them so that their Qt does not change.
ARMV6_SKIPPED=",qtlanguageserver,qtquickeffectmaker,qtquick3d,qtquicktimeline"
EXTRA_SUBMODULES="$ARMV6_SKIPPED"
EXTRA_SKIP=""
if echo | "$CXX_BIN" -dM -E -x c++ - 2>/dev/null | grep -q '__ARM_ARCH 6$'; then
  echo "ARMv6 target detected: skipping$ARMV6_SKIPPED"
  EXTRA_SUBMODULES=""
  EXTRA_SKIP="$ARMV6_SKIPPED"
fi

echo "CONFIGURE ... "
../src/configure --prefix=$TARGET_DIR/opt/mega \
  -no-sbom \
  -no-feature-sql \
  -no-feature-sqlmodel \
  -no-feature-androiddeployqt \
  -no-feature-designer \
  -no-feature-clangcpp \
  -egl \
  -opengl $OPENGL_OPT \
  -no-cups \
  -ltcg \
  -release \
  -force-debug-info \
  -disable-deprecated-up-to 0x060804 \
  -opensource -confirm-license \
  -nomake examples -nomake tests \
  -submodules qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qtnetworkauth,qtscxml,qttools,qttranslations,qtwayland$EXTRA_SUBMODULES \
  -skip qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtopcua,qtquick3dphysics,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwebchannel,qtwebview$EXTRA_SKIP \
  -xcb \
  -ssl -fontconfig

echo "COMPILE ... "
cmake --build . --parallel $jval

echo "INSTALL ... "
cmake --install .

# Clean up the build tree. "set -e" already aborted the script above if
# configure, compile or install failed, so reaching here means everything
# needed is installed under $TARGET_DIR/opt/mega; the build tree itself
# (object files, CMake/Ninja state) is multi-GB and no longer needed. The
# next run always starts fresh anyway (src/ above and build/ here are both
# wiped and recreated unconditionally), so nothing is lost by removing it.
echo "CLEAN ... "
cd "$ENV_ROOT"
rm -rf build
