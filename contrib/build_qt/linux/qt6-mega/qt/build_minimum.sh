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

# Download Qt package
download "https://download.qt.io/official_releases/qt/$mainver/$ver/single/$SRC_ARCHIVE" "$SRC_ARCHIVE"

# Get patches
#
# The qtbase CVEs (3512, 4211, 5455, 5992, 6338, 14575) and the qtimageformats
# CVE (5683) that were patched on top of 6.8.3 are now folded into the 6.8.4
# release itself (see the 6.8.4 release notes and the already-applied checks),
# so only the qtdeclarative, qtsvg and (newer, published after 6.8.4 shipped)
# qtbase fixes remain to be applied here.
mkdir -p patches
for p in \
CVE-2025-12385-qtdeclarative-6.8-0001.diff \
CVE-2025-12385-qtdeclarative-6.8-0002.diff \
CVE-2025-14576-qtdeclarative-6.8.diff \
CVE-2025-10728-qtsvg-6.8.diff \
CVE-2025-10729-qtsvg-6.8.diff \
CVE-2026-6210-qtsvg-6.8.diff \
CVE-2026-76151-qtbase-6.8.diff \
CVE-2026-19248-qtbase-6.8.diff
do
  download "https://download.qt.io/official_releases/qt/$mainver/$p" "patches/$p"
done

# Verify checksums
[ $download_only -eq 1 ] && exit 0
echo "CHECKSUM ... "
if ! echo 1da37a32a583e7856d6fc13357c8ff6ad3ef7b877b8d276713b85026426d5246 "$SRC_ARCHIVE" | sha256sum -c - \
|| ! echo c0fcc2971682c303b554c37617af337ed2ca36be9d6f5aa3702d4a2cf561f173 patches/CVE-2025-12385-qtdeclarative-6.8-0001.diff | sha256sum -c - \
|| ! echo 9bfe5e7f02d5d1bcc11355df01d6bef9016e434c5df3a371f88113e94047c7fd patches/CVE-2025-12385-qtdeclarative-6.8-0002.diff | sha256sum -c - \
|| ! echo 554c6381035326ea6dc315555d8d1591c707929ff3eabcbe6af747d10ea95458 patches/CVE-2025-14576-qtdeclarative-6.8.diff | sha256sum -c - \
|| ! echo cfb2399cdf094b378c40cfa3faebd2e2b69de1b910b63286986e081cda474a99 patches/CVE-2025-10728-qtsvg-6.8.diff | sha256sum -c - \
|| ! echo 7fe9c1a9e20e8919bca677f4cdd791cc0179a31669e8b5f5793dabddb094c727 patches/CVE-2025-10729-qtsvg-6.8.diff | sha256sum -c - \
|| ! echo a1edf7b97643432042446538bf8438ae3d5c1d7cf54d28528c9a8503c3cb9d08 patches/CVE-2026-6210-qtsvg-6.8.diff | sha256sum -c - \
|| ! echo 19683125f596b5278ff38461951ab778b1cc24a59065cc0721ff1a52e625f0c8 patches/CVE-2026-76151-qtbase-6.8.diff | sha256sum -c - \
|| ! echo 86c063884e0a274075f29d1aa452001cef7d7dfcee21b21eb9a7165679b4052a patches/CVE-2026-19248-qtbase-6.8.diff | sha256sum -c -
then
exit 1
fi

# Extract sources
echo "EXTRACT SOURCES ... "
[ -d src ] && rm -r src;
mkdir -p src && tar xf "$SRC_ARCHIVE" -C src --strip-components=1

# Apply patches
echo "APPLY PATCHES ... "

# CVE-2025-12385-0002 appends a tst_qquicktext.cpp test case that does not apply
# to the release test file (its source hunks do apply). Tests are not built
# (-nomake tests), so drop the trailing tests/ section and keep the source fix.
sed -i '/^diff --git a\/tests\//,$d' patches/CVE-2025-12385-qtdeclarative-6.8-0002.diff

# CVE-2026-19248's tst_qdom.cpp hunk is in the same situation: it does not
# apply against our vendored source (3 of 5 hunks fail even with --fuzz=5,
# confirmed by hand on 2026-09-15), and tests are not built anyway. Its
# qdom.cpp source hunk does apply, with patch's default fuzz -- our tree
# carries two extra lines ("first = nullptr;" / "last = nullptr;") that the
# upstream base commit this diff was rebased from didn't have yet.
sed -i '/^diff --git a\/tests\//,$d' patches/CVE-2026-19248-qtbase-6.8.diff

for p in \
CVE-2025-12385-qtdeclarative-6.8-0001.diff \
CVE-2025-12385-qtdeclarative-6.8-0002.diff \
CVE-2025-14576-qtdeclarative-6.8.diff
do
  echo "Applying patch: patches/$p"
  if ! patch -f --verbose -p1 -d src/qtdeclarative < patches/$p ; then
    echo "Applying patch: patches/$p failed" >&2
    exit 1
  fi
done

for p in \
CVE-2025-10728-qtsvg-6.8.diff \
CVE-2025-10729-qtsvg-6.8.diff \
CVE-2026-6210-qtsvg-6.8.diff
do
  echo "Applying patch: patches/$p"
  if ! patch -f --verbose -p1 -d src/qtsvg < patches/$p ; then
    echo "Applying patch: patches/$p failed" >&2
    exit 1
  fi
done

for p in \
CVE-2026-76151-qtbase-6.8.diff \
CVE-2026-19248-qtbase-6.8.diff
do
  echo "Applying patch: patches/$p"
  if ! patch -f --verbose -p1 -d src/qtbase < patches/$p ; then
    echo "Applying patch: patches/$p failed" >&2
    exit 1
  fi
done

# CVE-2025-23050-qtconnectivity-6.8.diff and CVE-2026-13326-qtconnectivity-6.8.diff
# are published under qt/6.8/ but are not applied here: qtconnectivity is not
# built (it is in the configure -skip list and absent from -submodules), so
# the vulnerable code never ships.
# for p in \
# CVE-2025-23050-qtconnectivity-6.8.diff \
# CVE-2026-13326-qtconnectivity-6.8.diff
# do
#   echo "Applying patch: patches/$p"
#   if ! patch -f --verbose -p1 -d src/qtconnectivity < patches/$p ; then
#     exit 1
#   fi
# done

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
  aarch64|arm64|armv7l|armv7*|armv8*|armhf)
    OPENGL_OPT=es2
    ;;
  *)
    OPENGL_OPT=desktop
    ;;
esac
echo "OpenGL backend: -opengl $OPENGL_OPT (`uname -m`)"

# Configure, compile and install each log to their own file under $ENV_ROOT
# (not under build/, which the clean step below removes once install
# succeeds) so an unattended build leaves a record of each stage to inspect
# afterwards. Plain ">" redirection (not "| tee") is deliberate: piping into
# tee would make the pipeline's exit status tee's, not the command's, so
# "set -e" (top of script) would silently ignore a failed configure/build and
# fall through to the next stage instead of aborting.
CONFIGURE_LOG="$ENV_ROOT/configure.log"
BUILD_LOG="$ENV_ROOT/build.log"
INSTALL_LOG="$ENV_ROOT/install.log"

echo "CONFIGURE ... (log: $CONFIGURE_LOG)"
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
  -submodules qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qtnetworkauth,qtscxml,qttools,qttranslations,qtwayland,qtlanguageserver,qtquickeffectmaker,qtquick3d,qtquicktimeline \
  -skip qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtopcua,qtquick3dphysics,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwebchannel,qtwebview \
  -xcb \
  -ssl -fontconfig > "$CONFIGURE_LOG" 2>&1

echo "COMPILE ... (log: $BUILD_LOG)"
cmake --build . --parallel $jval > "$BUILD_LOG" 2>&1

echo "INSTALL ... (log: $INSTALL_LOG)"
cmake --install . > "$INSTALL_LOG" 2>&1

# Clean up the build tree. "set -e" already aborted the script above if
# configure, compile or install failed, so reaching here means everything
# needed is installed under $TARGET_DIR/opt/mega; the build tree itself
# (object files, CMake/Ninja state) is multi-GB and no longer needed. The
# next run always starts fresh anyway (src/ above and build/ here are both
# wiped and recreated unconditionally), so nothing is lost by removing it.
echo "CLEAN ... "
cd "$ENV_ROOT"
rm -rf build
