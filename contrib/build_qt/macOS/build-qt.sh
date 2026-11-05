#!/bin/zsh -e
# The shebang flag is ignored when invoked as `zsh build-qt.sh`; make it explicit.
set -e

# Builds the Qt kit MEGAsync is built with on macOS: a universal (arm64 +
# x86_64) release build with separate debug info (dSYM), packaged as
# frameworks — the same profile as the official Qt prebuilt kits — with the
# patches from ../patches/<version> applied (security fixes and build fixes).
#
# Usage: ./build-qt.sh      (run it directly; see the note on the shebang above)
# Output: ~/Qt-build/<version>/<version>/macos (point your Qt kit / CMake
#         prefix path there). Sources and the build tree live next to it.
#
# Requirements: Xcode or the Command Line Tools, cmake and ninja on PATH.
#
# Environment overrides (all optional):
#   MEGA_NINJA_DIR          directory containing ninja, if it is not on PATH
#   MEGA_MACOS_SDK_VERSION  macOS SDK version to build against (default below)
#   MEGA_MACOS_SDK          full path to a macOS SDK, bypassing the lookup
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

# Build against a pinned macOS SDK, not the newest one installed here. Qt's
# configure tests only check that an API compiles and links, so a newer SDK
# lets them enable APIs that do not exist on the macOS versions the app
# supports (the dup3 case below). The SDK must not be newer than the one the
# machines that build the app with this kit use (`xcrun --show-sdk-version`
# there); older is fine. Xcode only ships its own SDK, so older ones are also
# looked up in the Command Line Tools (which keep previous SDKs installed).
MEGA_MACOS_SDK_VERSION="${MEGA_MACOS_SDK_VERSION:-26.5}"
if [ -z "${MEGA_MACOS_SDK}" ]; then
    for sdk_dir in "$(xcode-select -p)/Platforms/MacOSX.platform/Developer/SDKs" \
                   /Library/Developer/CommandLineTools/SDKs; do
        if [ -d "${sdk_dir}/MacOSX${MEGA_MACOS_SDK_VERSION}.sdk" ]; then
            MEGA_MACOS_SDK="${sdk_dir}/MacOSX${MEGA_MACOS_SDK_VERSION}.sdk"
            break
        fi
    done
fi
if [ ! -d "${MEGA_MACOS_SDK}" ]; then
    echo "macOS SDK ${MEGA_MACOS_SDK_VERSION} not found in Xcode or the Command Line Tools." >&2
    echo "Install it, or set MEGA_MACOS_SDK_VERSION / MEGA_MACOS_SDK (see the header of this script)." >&2
    exit 1
fi
echo "Using macOS SDK ${MEGA_MACOS_SDK}"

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
# CVE-2026-8168-0003 qsvgstyle_p.h), and git apply has no fuzz. The script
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

# qt5compat is intentionally not built: MEGAsync no longer uses Qt5Compat. Add
# it to -submodules if your branch still needs it (its patches are applied
# above regardless, so the sources are ready).
# A universal binary is a single (native) build with both target arches, so
# there is no cross-build host/target dance: one build dir, one prefix.
# -force-debug-info only takes effect alongside an explicit -release/-debug
# (it is a silent no-op on its own); with -separate-debug-info it produces
# the prebuilt kits' "release + dSYM" layout. The QT_FEATURE_* defines
# replicate the prebuilt kits' hardening CONFIG entries.
# dup3 is forced off: SDK 27 declares it as macOS 27+ only, and Qt's configure
# test only compiles, so it gets weak-imported and resolves to NULL on older
# macOS. QProcess calls it in the child before exec, so every child process
# crashes there: macdeployqt's otool/qmlimportscanner calls, and every
# QProcess::start in the app.
# Always configure from an empty build dir, like build_minimum.sh (Linux): a
# reused CMakeCache.txt turns every cached FEATURE_* into a forced value
# (QT_FORCE_FEATURE_*), and on this universal build that made configure fail
# with "x86intrin: Forcing to ON breaks its condition" (evaluated for arm64).
rm -rf "${MEGA_WORK_DIR}/${MEGA_QT_BUILD_DIR}"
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
     -DCMAKE_OSX_SYSROOT="${MEGA_MACOS_SDK}" \
     -DQT_FEATURE_stack_protector=ON \
     -DQT_FEATURE_trivial_auto_var_init_pattern=ON \
     -DQT_FEATURE_libcpp_hardening=ON \
     -DFEATURE_dup3=OFF
cmake --build . --parallel `sysctl -n hw.ncpu`
cmake --install .

# Post-install check. A weak import is a symbol that may be missing on older
# macOS: instead of failing at load time it resolves to NULL, and the first
# call crashes (that is how dup3 broke QProcess, see above). Only accept the
# ones Qt guards at runtime or that predate the minimum deployment target.
# If a new one shows up, find out which Qt feature pulls it in and either turn
# that feature off in configure (like dup3) or, if Qt null-checks it, add it
# here with the reason. Do not ship the kit with an unexplained one.
MEGA_ALLOWED_WEAK_IMPORTS=(
    __availability_version_check # Runtime behind @available / __builtin_available
    __os_activity_current        # macOS 10.12
    __os_log_default             # macOS 10.12
    ___ulock_wait2               # Null-checked in qfutex_mac_p.h
    ___ulock_wake                # Null-checked in qfutex_mac_p.h
    _csr_get_active_config       # Null-checked in qcore_mac.mm
    _kSecImportToMemoryOnly      # Behind __builtin_available(macOS 15) in qtls_st.cpp
)
unexpected_weak_imports=()
# Static libraries are scanned too: their weak imports end up in the app binary
# at link time, not in the kit. lipo rejects anything that is not Mach-O.
for binary in ${(0)"$(find "${MEGA_WORK_DIR}/${MEGA_QT_VER}/macos" -type f ! -path '*.dSYM/*' \( -perm -u+x -o -name '*.dylib' -o -name '*.a' \) -print0)"}; do
    for arch in $(lipo -archs "${binary}" 2> /dev/null); do
        for symbol in $(nm -m -arch "${arch}" "${binary}" 2> /dev/null | awk '/\(undefined\) weak external/ {print $4}'); do
            if (( ! ${MEGA_ALLOWED_WEAK_IMPORTS[(Ie)${symbol}]} )); then
                unexpected_weak_imports+=("${arch} ${symbol} in ${binary}")
            fi
        done
    done
done
if (( ${#unexpected_weak_imports} )); then
    echo "Unexpected weak imports (they resolve to NULL on macOS versions that lack them and crash on first call):" >&2
    print -l -- "${unexpected_weak_imports[@]}" >&2
    echo "Disable the Qt feature that uses them in configure, or allow-list them above if Qt guards them at runtime." >&2
    exit 1
fi
