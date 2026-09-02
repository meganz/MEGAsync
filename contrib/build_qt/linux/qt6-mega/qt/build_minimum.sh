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

ver=6.8.3
mainver=`echo $ver | awk -F"." '{print $1"."$2}'`
SRC_ARCHIVE="qt-everywhere-src-$ver.tar.xz"

# Download Qt package
download "https://download.qt.io/official_releases/qt/$mainver/$ver/single/$SRC_ARCHIVE" "$SRC_ARCHIVE"

# Get patches
mkdir -p patches
for p in \
CVE-2025-3512-qtbase-6.8.diff \
CVE-2025-4211-qtbase-6.8.diff \
CVE-2025-5455-qtbase-6.8.patch \
CVE-2025-14575-qtbase-6.8.diff \
CVE-2025-12385-qtdeclarative-6.8-0001.diff \
CVE-2025-12385-qtdeclarative-6.8-0002.diff \
CVE-2025-14576-qtdeclarative-6.8.diff \
CVE-2025-10728-qtsvg-6.8.diff \
CVE-2025-10729-qtsvg-6.8.diff \
CVE-2026-6210-qtsvg-6.8.diff \
CVE-2025-5683-qtimageformats-6.8.patch
do
  download "https://download.qt.io/official_releases/qt/$mainver/$p" "patches/$p"
done

# CVE-2025-5992: the patch published under qt/6.8/ was generated against a later
# 6.8-branch state where the PQ transfer functions were refactored, so 2 of its
# 4 hunks do not apply to the 6.8.3 release tarball. Generate a copy adapted to
# 6.8.3 inline instead (same fix: clamp the HLG/PQ transfer-function inputs to
# their valid input domain before evaluating them).
cat <<'CVE_2025_5992_EOF' > patches/CVE-2025-5992-qtbase-6.8.patch
diff --git a/src/gui/painting/qcolortransfergeneric_p.h b/src/gui/painting/qcolortransfergeneric_p.h
--- a/src/gui/painting/qcolortransfergeneric_p.h
+++ b/src/gui/painting/qcolortransfergeneric_p.h
@@ -17,6 +17,7 @@
 #include <QtGui/private/qtguiglobal_p.h>

 #include <cmath>
+#include <algorithm>

 QT_BEGIN_NAMESPACE

@@ -63,6 +64,7 @@ private:
     // HLG from linear [0-12] -> [0-1]
     static float hlgFromLinear(float x)
     {
+        x = std::clamp(x, 0.f, 12.f);
         if (x > 1.f)
             return m_hlg_a * std::log(x - m_hlg_b) + m_hlg_c;
         return std::sqrt(x * 0.25f);
@@ -71,6 +73,7 @@ private:
     // HLG to linear [0-1] -> [0-12]
     static float hlgToLinear(float x)
     {
+        x = std::clamp(x, 0.f, 1.f);
         if (x < 0.5f)
             return (x * x) * 4.f;
         return std::exp((x - m_hlg_c) / m_hlg_a) + m_hlg_b;
@@ -84,6 +87,7 @@ private:
     // PQ to linear [0-1] -> [0-64]
     static float pqToLinear(float x)
     {
+        x = std::clamp(x, 0.f, 1.f);
         x = std::pow(x, 1.f / m_pq_m2);
         return std::pow((m_pq_c1 - x) / (m_pq_c3 * x - m_pq_c2), (1.f / m_pq_m1)) * m_pq_f;
     }
@@ -91,6 +95,7 @@ private:
     // PQ from linear [0-64] -> [0-1]
     static float pqFromLinear(float x)
     {
+        x = std::clamp(x, 0.f, 64.f);
         x = std::pow(x * (1.f / m_pq_f), m_pq_m1);
         return std::pow((m_pq_c1 + m_pq_c2 * x) / (1.f + m_pq_c3 * x), m_pq_m2);
     }
CVE_2025_5992_EOF

# Verify checksums
[ $download_only -eq 1 ] && exit 0
echo "CHECKSUM ... "
if ! echo cdd3a69967208276bb01af7ace7dba0ba53e679f886a4cbe624225c60fb73f2c "$SRC_ARCHIVE" | sha256sum -c - \
|| ! echo 1e562a9f4a2cded2034e5e719c1e7dbc5cad6c0e3438940081e4b3371949cbb6 patches/CVE-2025-3512-qtbase-6.8.diff | sha256sum -c - \
|| ! echo 505ca17a214157d2d630bb36659ce48f651cf851131b82bbeb1fbc052544ad09 patches/CVE-2025-4211-qtbase-6.8.diff | sha256sum -c - \
|| ! echo d8d74a9e66845a0398fda9b53fc9a332fe7c91b6ca3aaba841aae63f8b780dc6 patches/CVE-2025-5455-qtbase-6.8.patch | sha256sum -c - \
|| ! echo ba38f40800208e13abc2fb811b9a660a8ba6c68a30046cc4b5ab53ffbefa3c57 patches/CVE-2025-14575-qtbase-6.8.diff | sha256sum -c - \
|| ! echo f4dbbd8837879f096cb2101d6a18ebe3208abad7f1d868aee3c8bd0b28ce1499 patches/CVE-2025-5683-qtimageformats-6.8.patch | sha256sum -c - \
|| ! echo cfb2399cdf094b378c40cfa3faebd2e2b69de1b910b63286986e081cda474a99 patches/CVE-2025-10728-qtsvg-6.8.diff | sha256sum -c - \
|| ! echo 7fe9c1a9e20e8919bca677f4cdd791cc0179a31669e8b5f5793dabddb094c727 patches/CVE-2025-10729-qtsvg-6.8.diff | sha256sum -c - \
|| ! echo c0fcc2971682c303b554c37617af337ed2ca36be9d6f5aa3702d4a2cf561f173 patches/CVE-2025-12385-qtdeclarative-6.8-0001.diff | sha256sum -c - \
|| ! echo 9bfe5e7f02d5d1bcc11355df01d6bef9016e434c5df3a371f88113e94047c7fd patches/CVE-2025-12385-qtdeclarative-6.8-0002.diff | sha256sum -c - \
|| ! echo 554c6381035326ea6dc315555d8d1591c707929ff3eabcbe6af747d10ea95458 patches/CVE-2025-14576-qtdeclarative-6.8.diff | sha256sum -c - \
|| ! echo a1edf7b97643432042446538bf8438ae3d5c1d7cf54d28528c9a8503c3cb9d08 patches/CVE-2026-6210-qtsvg-6.8.diff| sha256sum -c -
then
exit 1
fi

# Extract sources
echo "EXTRACT SOURCES ... "
[ -d src ] && rm -r src;
mkdir -p src && tar xf "$SRC_ARCHIVE" -C src --strip-components=1

# Apply patches
echo "APPLY PATCHES ... "
for p in \
CVE-2025-3512-qtbase-6.8.diff \
CVE-2025-4211-qtbase-6.8.diff \
CVE-2025-5455-qtbase-6.8.patch \
CVE-2025-14575-qtbase-6.8.diff \
CVE-2025-5992-qtbase-6.8.patch
do
  echo "Applying patch: patches/$p"
  if ! patch -f --verbose -p1 -d src/qtbase < patches/$p ; then
    echo "Applying patch: patches/$p failed" >&2
    exit 1
  fi
done

# CVE-2025-12385-0002 appends a tst_qquicktext.cpp test case that does not apply
# to the 6.8.3 test file (its source hunks do apply). Tests are not built
# (-nomake tests), so drop the trailing tests/ section and keep the source fix.
sed -i '/^diff --git a\/tests\//,$d' patches/CVE-2025-12385-qtdeclarative-6.8-0002.diff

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
CVE-2025-5683-qtimageformats-6.8.patch
do
  echo "Applying patch: patches/$p"
  if ! patch -f --verbose -p1 -d src/qtimageformats < patches/$p ; then
    echo "Applying patch: patches/$p failed" >&2
    exit 1
  fi
done

# for p in \
# CVE-2025-23050-qtconnectivity-5.15.diff
# do
#   echo "Applying patch: patches/$p"
#   if ! patch -f --verbose -p1 -d src/qtconnectivity < patches/$p ; then
#     exit 1
#   fi
# done

# Build
echo "BUILD ... "
mkdir -p build && cd build
[ -f config.cache ] && rm config.cache;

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

../src/configure --prefix=$TARGET_DIR/opt/mega \
  -no-sbom \
  -no-feature-sql \
  -no-feature-sqlmodel \
  -no-feature-androiddeployqt \
  -no-feature-designer \
  -no-feature-clangcpp \
  -egl \
  -opengl desktop \
  -no-cups \
  -ltcg \
  -opensource -confirm-license \
  -nomake examples -nomake tests \
  -submodules qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qtnetworkauth,qtscxml,qttools,qttranslations,qtwayland \
  -skip qtlanguageserver,qtquicktimeline,qtquick3d,qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtquickeffectmaker,qtopcua,qtquick3dphysics,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwebchannel,qtwebview \
  -xcb \
  -ssl -fontconfig 2>&1 | tee salconfigure.txt

cmake --build . --parallel $jval
cmake --install .
