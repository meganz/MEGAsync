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

REM An unelevated auto-update of an all-users installation cannot replace the
REM files that earlier versions installed from their Qt deployment: they are
REM owned by Administrators. So nothing deployed here may change one of them:
REM  - plugins go to a "plugins" subfolder (see installer\qt.conf) instead of
REM    the installation folder (platforms\, imageformats\...);
REM  - opengl32sw.dll is not deployed, and must not be: 5.x and 6.x shipped
REM    different copies, so no single one would be left alone by every update.
REM    Nothing loads it unless OpenGL is forced: Qt Quick renders with
REM    Direct3D 11 (WARP without a graphics driver), and no OpenGL context is
REM    created at start.
mkdir %MEGA_QT_DEPLOY_DIR%
%MEGA_QTPATH%\bin\windeployqt.exe --no-translations --no-compiler-runtime ^
 --skip-plugin-types qmltooling,sqldrivers,help,generic,qmllint,designer,qmlls^
 --no-system-d3d-compiler ^
 --no-system-dxc-compiler ^
 --no-patchqt ^
 --no-compiler-runtime ^
 --no-ffmpeg ^
 --no-opengl-sw ^
 --dir %MEGA_QT_DEPLOY_DIR% ^
 --plugindir %MEGA_QT_DEPLOY_DIR%\plugins ^
 --qmldir src\MEGASync\gui\qml\ ^
 build-x64-windows-mega\src\MEGASync\RelWithDebInfo\MEGAsync.exe
IF ERRORLEVEL 1 exit /b 1

IF EXIST %MEGA_QT_DEPLOY_DIR%\opengl32sw.dll (
	echo Error: %MEGA_QT_DEPLOY_DIR%\opengl32sw.dll must not be deployed.
	exit /b 1
)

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
 --no-opengl-sw ^
 --dir %MEGA_QT_DEPLOY_DIR% ^
 --plugindir %MEGA_QT_DEPLOY_DIR%\plugins ^
 --qmldir src\MEGASync\gui\qml\ ^
 build-x86-windows-mega\src\MEGASync\RelWithDebInfo\MEGAsync.exe
IF ERRORLEVEL 1 exit /b 1

IF EXIST %MEGA_QT_DEPLOY_DIR%\opengl32sw.dll (
	echo Error: %MEGA_QT_DEPLOY_DIR%\opengl32sw.dll must not be deployed.
	exit /b 1
)

