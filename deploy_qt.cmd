SET MEGA_QT_DEPLOY_DIR=qt-deploy-x64

IF [%MEGA_QTPATH%]==[] (
	IF NOT [%MEGAQTPATH%]==[] (
		SET MEGA_QTPATH=%MEGAQTPATH%
	) ELSE (
		SET MEGA_QTPATH=C:\Qt\6.8.4\msvc2022_64
	)
)

REM Clean up any previous leftovers
IF EXIST %MEGA_QT_DEPLOY_DIR% (
    rmdir /s /q %MEGA_QT_DEPLOY_DIR%
)

mkdir %MEGA_QT_DEPLOY_DIR%
%MEGA_QTPATH%\bin\windeployqt.exe --no-translations --no-compiler-runtime ^
 --skip-plugin-types qmltooling,sqldrivers,help,generic,qmllint,designer,qmlls^
 --no-system-d3d-compiler ^
 --no-system-dxc-compiler ^
 --no-patchqt ^
 --no-compiler-runtime ^
 --no-ffmpeg ^
 --dir %MEGA_QT_DEPLOY_DIR% ^
 --qmldir src\MEGASync\gui\qml\ ^
 build-x64-windows-mega\src\MEGASync\RelWithDebInfo\MEGAsync.exe

IF "%MEGA_SKIP_32_BIT_BUILD%" == "true" (
	GOTO :EOF
)

SET MEGA_QT_DEPLOY_DIR=qt-deploy-x86

REM Clean up any previous leftovers
IF EXIST %MEGA_QT_DEPLOY_DIR% (
    rmdir /s /q %MEGA_QT_DEPLOY_DIR%
)

mkdir %MEGA_QT_DEPLOY_DIR%
%MEGA_QTPATH%\..\msvc2022_32\bin\windeployqt.exe --no-translations --no-compiler-runtime ^
 --skip-plugin-types qmltooling,sqldrivers,help,generic,qmllint,designer,qmlls^
 --no-system-d3d-compiler ^
 --no-system-dxc-compiler ^
 --no-patchqt ^
 --no-compiler-runtime ^
 --no-ffmpeg ^
 --dir %MEGA_QT_DEPLOY_DIR% ^
 --qmldir src\MEGASync\gui\qml\ ^
 build-x86-windows-mega\src\MEGASync\RelWithDebInfo\MEGAsync.exe

