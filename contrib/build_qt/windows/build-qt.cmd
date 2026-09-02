@echo off
setlocal enabledelayedexpansion

SET MEGA_QT_MAJ_VER=6
SET MEGA_QT_MIN_VER=8
SET MEGA_QT_DOT_VER=3
SET MEGA_QT_VER=%MEGA_QT_MAJ_VER%.%MEGA_QT_MIN_VER%.%MEGA_QT_DOT_VER%

SET MEGA_QT_BASEURL=https://download.qt.io

SET MEGA_QT_OGLSWURL=%MEGA_QT_BASEURL%/development_releases/prebuilt/llvmpipe/windows
SET MEGA_QT_OGLSW_SHA_FILE=sha256sums.txt

SET MEGA_PATCHES_DIR=%CD%\..\patches
SET MEGA_WORK_DIR=C:\Qt\%MEGA_QT_VER%

SET MEGA_QT_SRC_DIR=%MEGA_WORK_DIR%\Src

SET MEGA_SRC_PREFIX=qt-everywhere-src-%MEGA_QT_VER%
SET MEGA_SRC_ARCHIVE=%MEGA_SRC_PREFIX%.tar.xz
SET MEGA_QT_SRCURL=%MEGA_QT_BASEURL%/official_releases/qt/%MEGA_QT_MAJ_VER%.%MEGA_QT_MIN_VER%/%MEGA_QT_VER%/single/%MEGA_SRC_ARCHIVE%

mkdir %MEGA_WORK_DIR%
cd %MEGA_WORK_DIR%

IF NOT EXIST %MEGA_QT_SRC_DIR% (
  REM Get sources
  IF NOT EXIST %MEGA_SRC_ARCHIVE% (
    curl -L -o %MEGA_SRC_ARCHIVE% %MEGA_QT_SRCURL%
  )

  7z x %MEGA_SRC_ARCHIVE% -so | 7z x -aoa -si -ttar
  move %MEGA_SRC_PREFIX% %MEGA_QT_SRC_DIR%

  REM apply patches
  cd %MEGA_QT_SRC_DIR%
  FOR /D %%M in (%MEGA_PATCHES_DIR%\%MEGA_QT_VER%\*) DO (
    FOR %%I IN (%%M\*) DO (
      echo %%I|findstr /r /c:".*\\[0-9][0-9]\.all\..*">nul 2>&1
      IF !ERRORLEVEL! EQU 0 (
        echo "Applying %%I"
        git apply --directory=%%~nM --ignore-whitespace %%I
      ) ELSE (
        echo %%I|findstr /r /c:".*\\[0-9][0-9]\.win\..*">nul 2>&1
        IF !ERRORLEVEL! EQU 0 (
          echo "Applying %%I"
          git apply --directory=%%~nM --ignore-whitespace %%I
        )
      )
    )
  )
  cd ..
)

REM We only need to build the 32 bits version
REM call :buildAndInstallQt msvc2022_64, amd64, opengl32sw-64-mesa_11_2_2-signed_sha256.7z
REM call :buildAndInstallQt arm64, x86_arm64, opengl32sw-32-mesa_11_2_2-signed_sha256.7z
call :buildAndInstallQt msvc2022_32, x86, opengl32sw-32-mesa_11_2_2-signed_sha256.7z

goto :finish

:buildAndInstallQt
SET ARCH_FOLDER=%~1
SET ARCH_TAG=%~2
SET MEGA_QT_OGLSW_FILE=%~3

mkdir build-%ARCH_FOLDER%
cd build-%ARCH_FOLDER%
call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat" %ARCH_TAG%
call %MEGA_QT_SRC_DIR%\configure ^
  -submodules qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qt5compat,qtnetworkauth,qtscxml,qttools,qttranslations ^
  -skip qtlanguageserver,qtquicktimeline,qtquick3d,qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtopcua,qtquick3dphysics,qtquickeffectmaker,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwayland,qtwebchannel,qtwebview ^
  -disable-deprecated-up-to 0x060800 ^
  -opensource -confirm-license ^
  -nomake tests ^
  -nomake examples ^
  -schannel ^
  -prefix %MEGA_WORK_DIR%\%ARCH_FOLDER% ^
  -qt-zlib ^
  -no-jasper ^
  -qt-libjpeg ^
  -qt-libpng ^
  -qt-freetype ^
  -qt-pcre ^
  -qt-harfbuzz ^
  -force-debug-info ^
  -opengl dynamic
call cmake --build . --parallel
call cmake --install .

REM Install opengl32sw.dll
curl -L -o %MEGA_QT_OGLSW_FILE% %MEGA_QT_OGLSWURL%/%MEGA_QT_OGLSW_FILE%
curl -L -o %MEGA_QT_OGLSW_SHA_FILE% %MEGA_QT_OGLSWURL%/%MEGA_QT_OGLSW_SHA_FILE%
type %MEGA_QT_OGLSW_SHA_FILE% | findstr "%MEGA_QT_OGLSW_FILE%" >%MEGA_QT_OGLSW_FILE%.sha256
for /f "tokens=1" %%a in (%MEGA_QT_OGLSW_FILE%.sha256) do (
  set "GOOD_SHA=%%a"
)
set /a count=1
for /f "skip=1 delims=:" %%a in ('CertUtil -hashfile %MEGA_QT_OGLSW_FILE% SHA256') do (
  if !count! equ 1 set "DL_SHA=%%a"
  set/a count+=1
)
echo "SHA256 for %MEGA_QT_OGLSW_FILE%. Expected %GOOD_SHA%, got %DL_SHA%"
IF NOT "%DL_SHA%" == "%GOOD_SHA%" (
  echo "Bad SHA256 for %MEGA_QT_OGLSW_FILE%."
  GOTO :EOF
)
7z x -aoa -o%MEGA_WORK_DIR%\%ARCH_FOLDER%\bin %MEGA_QT_OGLSW_FILE%

exit /b 0

:finish
