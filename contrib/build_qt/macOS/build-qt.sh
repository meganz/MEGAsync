#!/bin/zsh -e
# The shebang flag is ignored when invoked as `zsh build-qt.sh`; make it explicit.
set -e

# Builds Qt for macOS as a universal (arm64 + x86_64) release kit with
# separate debug info (dSYM), packaged as frameworks — the same profile as
# the official Qt prebuilt kits, so app builds behave identically to the
# 6.8.3 prebuilt kit.
#
# Requirements: Xcode (command line tools), cmake and ninja on PATH.
#
# Note on sources: 6.8.4+ are delayed LTS open-source drops, published with the
# "opensource" infix (qt-everywhere-opensource-src-<ver>.tar.xz). Releases up
# to 6.8.3 used qt-everywhere-src-<ver>.tar.xz; adjust MEGA_SRC_PREFIX if
# building one of those.

# Ninja is Qt6's default generator. If it is not already on PATH, pick it up
# from a Qt installation (Tools/Ninja); set MEGA_NINJA_DIR to use a copy in a
# custom location.
if ! command -v ninja > /dev/null; then
    for ninja_dir in "${MEGA_NINJA_DIR}" "${HOME}/Qt/Tools/Ninja"; do
        if [ -n "${ninja_dir}" ] && [ -x "${ninja_dir}/ninja" ]; then
            export PATH="${ninja_dir}:${PATH}"
            break
        fi
    done
fi

for tool in cmake ninja; do
    if ! command -v $tool > /dev/null; then
        echo "$tool not found on PATH" >&2
        exit 1
    fi
done

MEGA_QT_MAJ_VER=6
MEGA_QT_MIN_VER=8
MEGA_QT_DOT_VER=4
MEGA_QT_VER=$MEGA_QT_MAJ_VER.$MEGA_QT_MIN_VER.$MEGA_QT_DOT_VER

MEGA_SRC_PREFIX="qt-everywhere-opensource-src-${MEGA_QT_VER}"
MEGA_SRC_ARCHIVE="${MEGA_SRC_PREFIX}.tar.xz"
MEGA_QT_SRCPATH="${MEGA_QT_MAJ_VER}.${MEGA_QT_MIN_VER}/${MEGA_QT_VER}/single/${MEGA_SRC_ARCHIVE}"
# Qt moves older releases from official_releases to archive; try both
MEGA_QT_SRCURL="https://download.qt.io/official_releases/qt/${MEGA_QT_SRCPATH}"
MEGA_QT_SRCURL_ARCHIVE="https://download.qt.io/archive/qt/${MEGA_QT_SRCPATH}"
# From md5sums.txt published next to the archive
MEGA_SRC_ARCHIVE_MD5="b943d042e97dfd69ac03002d07cc71a8"

MEGA_PATCHES_DIR="${0:A:h}/../patches/${MEGA_QT_VER}"
MEGA_WORK_DIR="${HOME}/Qt-build/${MEGA_QT_VER}"
MEGA_QT_SOURCES_DIR="${MEGA_QT_VER}-sources"
MEGA_QT_BUILD_DIR="${MEGA_QT_VER}-build"

mkdir -p $MEGA_WORK_DIR
cd $MEGA_WORK_DIR
mkdir -p $MEGA_QT_VER

# Get sources (the archive itself is immutable per version, so only fetch it
# if not already on disk)
if [ ! -f "${MEGA_SRC_ARCHIVE}" ]; then
    curl -fL --retry 3 -o "${MEGA_SRC_ARCHIVE}" "${MEGA_QT_SRCURL}" \
        || curl -fL --retry 3 -o "${MEGA_SRC_ARCHIVE}" "${MEGA_QT_SRCURL_ARCHIVE}"
fi
if [ "$(md5 -q ${MEGA_SRC_ARCHIVE})" != "${MEGA_SRC_ARCHIVE_MD5}" ]; then
    echo "Bad MD5 for ${MEGA_SRC_ARCHIVE}" >&2
    exit 1
fi

# Always re-extract and re-patch, even if the sources dir already exists from
# a previous run: patch files can change between builds (new CVE fixes,
# corrections to a local patch), and reusing a stale, already-patched tree
# would silently ship the old code. Same policy as build-qt.ps1 (Windows).
rm -rf "${MEGA_QT_SOURCES_DIR}"
mkdir -p "${MEGA_QT_SOURCES_DIR}"
tar -xJf "${MEGA_SRC_ARCHIVE}" -C "${MEGA_QT_SOURCES_DIR}" --strip-components=1

# Apply patches with patch(1), like build_minimum.sh (Linux) and build-qt.ps1
# (Windows), not git apply: some upstream CVE diffs only apply with patch's
# default fuzz against the real 6.8.4 tree (e.g. CVE-2026-19248 qdom.cpp,
# CVE-2026-8168-0001 qsvgstyle_p.h), and git apply has no fuzz. The script
# runs with -e, so a failed patch still aborts the build.
cd "${MEGA_QT_SOURCES_DIR}"
for patch_directory in ${MEGA_PATCHES_DIR}/*; do
    submodule=$(basename "${patch_directory}")
    for file in $(find -E ${patch_directory} -type f -regex '.*/[0-9]{2}.(macx|all).*' | sort); do
        echo "Applying patch ${file}"
        patch -f --verbose -p1 -d "${submodule}" < "${file}"
    done
done
cd ..

# qt5compat is intentionally not built: Qt5Compat usages were removed from the
# app in SNC-6590. Add it back to -submodules if an older branch needs it.
# A universal binary is a single (native) build with both target arches, so
# there is no cross-build host/target dance: one build dir, one prefix.
# -force-debug-info only takes effect alongside an explicit -release/-debug
# (it is a silent no-op on its own); with -separate-debug-info it produces
# the prebuilt kits' "release + dSYM" layout. The QT_FEATURE_* defines
# replicate the prebuilt kits' hardening CONFIG entries.
mkdir -p "${MEGA_WORK_DIR}/${MEGA_QT_BUILD_DIR}"
cd "${MEGA_WORK_DIR}/${MEGA_QT_BUILD_DIR}"
"../${MEGA_QT_SOURCES_DIR}/configure" \
  -prefix "${MEGA_WORK_DIR}/${MEGA_QT_VER}/macos" \
  -submodules qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qtnetworkauth,qtscxml,qttools,qttranslations \
  -skip qtlanguageserver,qtquicktimeline,qtquick3d,qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtopcua,qtquick3dphysics,qtquickeffectmaker,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwayland,qtwebchannel,qtwebview \
  -disable-deprecated-up-to 0x060800 \
  -opensource -confirm-license \
  -nomake examples -nomake tests \
  -release -force-debug-info -separate-debug-info \
  -framework -reduce-exports -no-pkg-config \
  -- -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
     -DQT_FEATURE_stack_protector=ON \
     -DQT_FEATURE_trivial_auto_var_init_pattern=ON \
     -DQT_FEATURE_libcpp_hardening=ON
cmake --build . --parallel `sysctl -n hw.ncpu`
cmake --install .
