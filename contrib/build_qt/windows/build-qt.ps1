#Requires -Version 5.1
<#
.SYNOPSIS
    Build and install Qt for MEGAsync on Windows.

.DESCRIPTION
    PowerShell port of build-qt.cmd. Downloads the Qt source archive, verifies
    its SHA256, applies the MEGA patch set, then configures/builds/installs the
    requested architectures and bundles the software OpenGL (opengl32sw.dll).

    Run from a shell that can locate 7z, patch and cmake on PATH. "patch" ships
    with Git for Windows under <git-install-dir>\usr\bin, but is only added to
    PATH if "Use Git and optional Unix tools from the Command Prompt" was chosen
    during install (not the default) -- add it to PATH manually otherwise.

.PARAMETER Architectures
    Which architecture(s) to build/install. Defaults to all three. msvc2022_64
    must be built (this run or a previous one, see -SkipCompleted) before
    arm64, since arm64's cross-build uses it as the host toolchain.

.PARAMETER SkipCompleted
    Skip an architecture that already has a completion marker from a previous
    successful run of this script (C:\Qt\<ver>\<arch>.done), instead of
    rebuilding it from scratch. Off by default -- rebuilding everything is the
    safer, more predictable default; opt in explicitly when resuming after a
    partial failure (e.g. -Architectures arm64 -SkipCompleted once the ARM64
    toolchain is installed, after msvc2022_64/msvc2022_32 already succeeded).

.EXAMPLE
    .\build-qt.ps1 -Architectures msvc2022_64,msvc2022_32
    Build only x64/x86, e.g. when the ARM64 build tools aren't installed yet.

.EXAMPLE
    .\build-qt.ps1 -Architectures arm64 -SkipCompleted
    Build only arm64, leaving already-completed msvc2022_64/msvc2022_32 alone.
#>

param(
    [ValidateSet('msvc2022_64', 'msvc2022_32', 'arm64')]
    [string[]]$Architectures = @('msvc2022_64', 'msvc2022_32', 'arm64'),

    [switch]$SkipCompleted
)

# Force English so PowerShell's own error/exception text (and most .NET-based
# tooling) is consistent and greppable regardless of the machine's configured
# locale -- the megasync_tools scripts that drive this one have hit French
# and Spanish messages for the exact same error on different machines. This
# does NOT cover pure native Win32 tools with their own MUI resources (7z,
# cmake, MSVC's cl.exe/link.exe still follow the OS's installed UI language;
# there's no supported switch here to override that).
[System.Threading.Thread]::CurrentThread.CurrentUICulture = 'en-US'
[System.Threading.Thread]::CurrentThread.CurrentCulture = 'en-US'

$ErrorActionPreference = 'Stop'

# Fail fast, before the ~1GB download/extract, if "patch" can't be found.
# It ships with Git for Windows under usr\bin, but that's only on PATH if
# "Use Git and optional Unix tools from the Command Prompt" was chosen during
# install (not the default). git.exe itself IS reliably on PATH -- everyone
# building this repo needs it -- so use its location as a breadcrumb to find
# patch.exe without requiring manual PATH setup. This isn't a real dependency
# on git (nothing else in this script uses it): it's just how we locate a
# tool git-for-windows already ships.
function Find-PatchExe {
    $cmd = Get-Command patch -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $gitCmd = Get-Command git -ErrorAction SilentlyContinue
    if ($gitCmd) {
        $gitRoot = Split-Path (Split-Path $gitCmd.Source)  # .../cmd/git.exe -> <git-install-dir>
        $candidate = Join-Path $gitRoot 'usr\bin\patch.exe'
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }

    throw "patch.exe not found on PATH, nor under Git for Windows' usr\bin. " +
          "Install Git for Windows (which bundles patch.exe) or add it to PATH manually."
}
$MegaPatchExe = Find-PatchExe

# Native-command failures are detected explicitly via $LASTEXITCODE below.
# Streaming to disk is far faster without the progress renderer.
$ProgressPreference = 'SilentlyContinue'

# ---- Version / locations --------------------------------------------------
$MegaQtMajVer = '6'
$MegaQtMinVer = '8'
$MegaQtDotVer = '4'
$MegaQtVer    = "$MegaQtMajVer.$MegaQtMinVer.$MegaQtDotVer"

$MegaQtBaseUrl      = 'https://download.qt.io'
$MegaQtOglSwUrl     = "$MegaQtBaseUrl/development_releases/prebuilt/llvmpipe/windows"
$MegaQtOglSwShaFile = 'sha256sums.txt'

# patches live at <this script dir>\..\patches, regardless of the working directory
$MegaPatchesDir = Join-Path $PSScriptRoot '..\patches'
$MegaWorkDir    = "C:\Qt\$MegaQtVer"
$MegaQtSrcDir   = Join-Path $MegaWorkDir 'Src'

# Warn (don't fail) if Windows long-path support isn't enabled. It's off by
# default; without it, some qtdeclarative style-plugin object files (autogen
# names are prefixed with the target name, e.g. under .../quickcontrols/
# fluentwinui3/impl/...) can exceed MAX_PATH and the build fails partway
# through with a confusing "cannot open file" -- but not always (measured by
# hand on 2026-09-02: the specific file CMake's own CMAKE_OBJECT_PATH_MAX
# warning flagged was actually fine even without this, since it used the
# ${CONFIGURATION} placeholder's length, longer than any real config name).
# Since it's not reliably a real problem, just flag it instead of blocking
# the build outright.
$longPathsKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem'
$longPathsEnabled = (Get-ItemProperty -Path $longPathsKey -Name 'LongPathsEnabled' -ErrorAction SilentlyContinue).LongPathsEnabled
if ($longPathsEnabled -ne 1) {
    Write-Warning ("Windows long-path support is not enabled. Some deeply-nested " +
        "qtdeclarative object file paths under $MegaWorkDir may exceed MAX_PATH " +
        "and fail to build. Enable it (as admin) with:`n" +
        "  New-ItemProperty -Path '$longPathsKey' -Name LongPathsEnabled -Value 1 -PropertyType DWord -Force`n" +
        "then reboot or sign out/in. Continuing anyway.")
}

# Archive is named "...-opensource-src..." but unpacks to "...-src..." (no "opensource")
$MegaSrcPrefix  = "qt-everywhere-src-$MegaQtVer"
$MegaSrcArchive = "qt-everywhere-opensource-src-$MegaQtVer.zip"
# SHA256 of the source archive (update whenever the version above changes)
$MegaSrcSha     = 'f56ea93356ece3bca727815233b86d9e1242d28d418074389fadce683227c87c'
# Qt moves older releases from official_releases to archive; try both
$MegaQtSrcPath  = "qt/$MegaQtMajVer.$MegaQtMinVer/$MegaQtVer/single/$MegaSrcArchive"
$MegaQtSrcUrls  = @("$MegaQtBaseUrl/official_releases/$MegaQtSrcPath", "$MegaQtBaseUrl/archive/$MegaQtSrcPath")

# SHA256 of each patch file, keyed by its upstream filename (i.e. the local
# "<order>.<os>." prefix stripped). Captured from
# https://download.qt.io/archive/qt/6.8/<name>.sha256 on 2026-09-01, and on
# 2026-10-23 for the CVE-2026-8168 zip members, CVE-2026-101201,
# CVE-2026-105923, CVE-2026-16762, CVE-2026-96432, CVE-2026-78253,
# CVE-2026-82292 and CVE-2026-79616.
# CVE-2026-105924, CVE-2026-105946, CVE-2026-107157, CVE-2026-107472 and
# CVE-2026-107590 had no .sha256 published when fetched on 2026-10-26; Qt
# published them on 2026-10-27 and they match the hashes below (except
# CVE-2026-107590, trimmed locally -- see its exception).
# A patch not listed here (e.g. a locally-authored one) is applied unverified.
# Re-capture and update this table whenever patches/ changes.
#
# CVE-2026-8168 (qtsvg): Qt first published five diffs (-0000..-0004), then
# re-published the fix as CVE-2026-8168-qtsvg-6.8.zip (sha256
# 3435b23c614f367f22e4d1697363aaa7dcf5581e8edf0035adc625636902ebef) with ten
# diffs (-0001..-0010): the original five, renumbered, plus the destructor and
# detectCycles() follow-ups, the iterative style apply/revert, the pattern/
# mask QSvgExtraStates propagation and two test-only patches. patches/ holds
# the zip's set and numbering; the members are not published individually,
# so their hashes below are of the extracted files.
#
# Exception: CVE-2026-8168-qtsvg-6.8-0002.diff's hash below is NOT the zip
# member's (that's 73c57e4ff97f96689925d0eea122a8c7c9ac51acad4f853186f8c29e074f0da5).
# Its qsvgtinydocument.cpp hunk assumes `~QSvgTinyDocument() = default;` where
# real 6.8.4 has `{` / `}` on two lines; the first publication was also
# truncated (hunk header 7/12 with only 6/11 lines present). Confirmed by hand
# on 2026-09-01 and again on 2026-10-23 (the zip member still fails that hunk)
# against a real, freshly-extracted, checksum-verified 6.8.4 tree. Corrected
# the hunk locally to match; hash below is of our fixed file, not Qt's.
#
# Exception: CVE-2026-96432-qtbase-6.8.diff's hash below is NOT Qt's
# published one (that's c90b493a7983be3ebfabaeb337496a693268843c7e52ec4727bfbadddca2d4ba).
# Confirmed by hand on 2026-10-23 against a real, freshly-extracted,
# checksum-verified 6.8.4 tree: the qhttp2connection.cpp hunk applies, but
# the tst_qhttp2connection.cpp slot-declaration hunk does not (6.8.4's test
# class lacks the neighbouring slots it expects) and isn't needed anyway
# (-nomake tests). Dropped that trailing "diff --git a/tests/" section
# locally, as for CVE-2026-19248 below; hash below is of that trimmed file.
#
# Exception: CVE-2026-79616-qtdeclarative-6.8.diff's hash below is NOT Qt's
# published one (that's df8dac60584ccf9a6de47b05af50c4714ffda833858baa58e65c565ba58fdad7).
# Confirmed by hand on 2026-10-23 against a real, freshly-extracted,
# checksum-verified 6.8.4 tree: both src/quick/util/qquicksvgparser hunks
# apply, but the tests/auto/quick/qquickcanvasitem/data/tst_svgpath.qml hunk
# does not (that test file differs in 6.8.4) and tests aren't built. Dropped
# the two trailing "diff --git a/tests/" sections locally; hash below is of
# that trimmed file.
#
# Exception: CVE-2026-107590-qt5compat-6.8.diff's hash below is NOT Qt's
# published one (that's 9b0796ea1348a797c6965edb4c281b5f044bfb331fabfb79ec1490bfd37e7959).
# It is stored without its tests/auto/core5/codecs/qtextcodec/tst_qtextcodec.cpp
# section: its first test hunk does not apply to 6.8.4 (confirmed 2026-10-26
# on a real, freshly-extracted, checksum-verified tree; the qiconvcodec.cpp
# hunk applies) and tests aren't built. Hash below is of that trimmed file.
#
# Exception: CVE-2026-19248-qtbase-6.8.diff's hash below is also NOT Qt's
# published one (that's 86c063884e0a274075f29d1aa452001cef7d7dfcee21b21eb9a7165679b4052a).
# Confirmed by hand on 2026-09-15 against a real, freshly-extracted,
# checksum-verified 6.8.4 tree: the qdom.cpp hunk applies fine (with patch's
# default fuzz -- our tree carries two extra lines, "first = nullptr;" /
# "last = nullptr;", that the upstream base commit this diff was rebased from
# didn't have yet), but the accompanying tst_qdom.cpp hunk does not apply at
# all (3 of 5 hunks fail even with --fuzz=5) and isn't needed anyway (tests
# aren't built, -nomake tests above). Dropped that trailing "diff --git
# a/tests/" section locally, mirroring how build_minimum.sh (Linux) handles
# the structurally identical CVE-2025-12385-qtdeclarative-6.8-0002 case; hash
# below is of that trimmed file, not Qt's.
$MegaPatchSha256 = @{
    'CVE-2025-12385-qtdeclarative-6.8-0001.diff' = 'c0fcc2971682c303b554c37617af337ed2ca36be9d6f5aa3702d4a2cf561f173'
    'CVE-2025-12385-qtdeclarative-6.8-0002.diff' = '9bfe5e7f02d5d1bcc11355df01d6bef9016e434c5df3a371f88113e94047c7fd'
    'CVE-2025-14576-qtdeclarative-6.8.diff'    = '554c6381035326ea6dc315555d8d1591c707929ff3eabcbe6af747d10ea95458'
    'CVE-2025-10728-qtsvg-6.8.diff'            = 'cfb2399cdf094b378c40cfa3faebd2e2b69de1b910b63286986e081cda474a99'
    'CVE-2025-10729-qtsvg-6.8.diff'            = '7fe9c1a9e20e8919bca677f4cdd791cc0179a31669e8b5f5793dabddb094c727'
    'CVE-2026-6210-qtsvg-6.8.diff'             = 'a1edf7b97643432042446538bf8438ae3d5c1d7cf54d28528c9a8503c3cb9d08'
    'CVE-2026-8168-qtsvg-6.8-0001.diff'        = '51e249f61dd5f3da75d2f8efae700375ddfa5e7e90d0c384b3dc6afde034d2c1'
    'CVE-2026-8168-qtsvg-6.8-0002.diff'        = 'cececa56f77d42838c95dec76549d6a8791cdfed481ce73a8bad2bf0e19a1166'
    'CVE-2026-8168-qtsvg-6.8-0003.diff'        = '68f9390029492c1eefe5e0a2c63687b6536c21267c5b55ad590061cac444c42b'
    'CVE-2026-8168-qtsvg-6.8-0004.diff'        = 'b9ae1a5d015d664dc9230e6a59019eec9f3cc913ebeab642ef46186f5f845e5b'
    'CVE-2026-8168-qtsvg-6.8-0005.diff'        = 'd544c57cdd5c1cecfbfe53d35229cbe225e02d47a13b4ac92ece7afe1c0cb9d8'
    'CVE-2026-8168-qtsvg-6.8-0006.diff'        = 'e08ad649fbbc58029ed1922617f9750f5f22a2210188f0c5b3308e0bcbcc18d8'
    'CVE-2026-8168-qtsvg-6.8-0007.diff'        = '83f5a4fa886284c3871dfbb369d38e51136dcfb539f60ff499e8a15c3f589aa3'
    'CVE-2026-8168-qtsvg-6.8-0008.diff'        = 'd08c8e1cc0fa6cdb6f3113c6ca01731a8fa82bac9d8cb3779a128e6759fc8d7e'
    'CVE-2026-8168-qtsvg-6.8-0009.diff'        = '5cabfbd593040cdad271cc95f023f62a4a8cf2e1171417ab81cdb5f4195ef389'
    'CVE-2026-8168-qtsvg-6.8-0010.diff'        = 'd4dd29f17a709efaf2f75825d9cf82e6749c0a9fcfad3da58cd9fa800e10f78c'
    'CVE-2026-76151-qtbase-6.8.diff'           = '19683125f596b5278ff38461951ab778b1cc24a59065cc0721ff1a52e625f0c8'
    'CVE-2026-19248-qtbase-6.8.diff'           = '924b8e3759b4762d6e50d6247e8cd58243989219f6429df468416a65ed9ec4f3'
    'CVE-2026-105923-qtbase-6.8-0001.diff'     = '1d1c427f0405d9c658daad11b23ac9570fdb3407d0ed02b54f58129f7433781a'
    'CVE-2026-96432-qtbase-6.8.diff'           = '124363b647bc41e721f404b465dc8d020bf4d8a8ed9945db84b2dd58af2b1b25'
    'CVE-2026-16762-qtbase-6.8-0001.diff'      = '0ba2394f6933d8f0558c069b6fb2d9ed72d6d172875e0c2f04ae0060bd7f6b59'
    'CVE-2026-16762-qtbase-6.8-0002.diff'      = '5c4b3e31cfc14026ad01ef76fa9fa8a266ccd7aa8426d306b53b1f91771211af'
    'CVE-2026-78253-qtbase-6.8.diff'           = '8a4f44fa40d4b46d0d2582652d84598f2ac55fcd4a53ecebc23ae5e381a3252a'
    'CVE-2026-82292-qtbase-6.8.diff'           = '45dfe852abebfee03f417c3c905bf90a3ecbe7a1c135e243ff85b693bc7e5cbf'
    'CVE-2026-105924-qtbase-6.8.diff'          = '11cc8db5992974c79a0cec0b86c7181921869924d7896ef4005ace46f4e09bb0'
    'CVE-2026-105946-qtbase-6.8-0001.diff'     = 'c87d428ff0f64f7ddbe8de06afccae0b6c71e506b2e1699b08ac890d6c51561c'
    'CVE-2026-105946-qtbase-6.8-0002.diff'     = '24385d704582d54adcf433bde23bf87e69f18b55cd9f9114a53af8fac3a0761d'
    'CVE-2026-105946-qtbase-6.8-0003.diff'     = 'fc3c3d21b1f0234d6488e3d95f482e2ce464372fc7dfc15fde80b20632ccacfb'
    'CVE-2026-107157-qtbase-6.8.diff'          = '7a971211f39e4e14e82b4b3f1c96401bd44c28326c3c5b5ea5d8f379d38ec869'
    'CVE-2026-79616-qtdeclarative-6.8.diff'    = '46eb0db005405c7e91c9561fb1d4dd411a9f31608ebb8bbb88e90a65b32d62e1'
    'CVE-2026-101201-qtqt5compat-6.8-0001.diff' = 'b3d4e318fc8f4a903b1347921e690e2b79843473d81e107bca8e3f75bed1c263'
    'CVE-2026-101201-qtqt5compat-6.8-0002.diff' = '776e98aa60140d4720f1c2d8102112ae823265d6cb4bcc50bb3205bcef153aea'
    'CVE-2026-107472-qt5compat-6.8.diff'       = '76b9bdcd8aa4e0b104bcb10546f263adf9e233d3d783387bd85b0a2ffc917b2a'
    'CVE-2026-107590-qt5compat-6.8.diff'       = 'b3dfbcf56107ab03775ecfd4fcba4233e11144083159850454a3fe684822b6da'
}

# ---- Helpers --------------------------------------------------------------
function Set-WorkingDir {
    # Set-Location updates $PWD but not [Environment]::CurrentDirectory, which is
    # the directory child processes (7z, git, cmd) actually inherit. Keep both in
    # sync so native commands and cmdlets always agree on the working directory.
    param([Parameter(Mandatory)][string]$Path)
    Set-Location -LiteralPath $Path
    [System.Environment]::CurrentDirectory = (Get-Location).ProviderPath
}

function Test-FileSha256 {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$Expected
    )
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
    Write-Host "SHA256 for $Path. Expected $Expected, got $actual"
    # -ne on strings is case-insensitive: Get-FileHash returns upper-case hex.
    if ($actual -ne $Expected) {
        throw "Bad SHA256 for $Path."
    }
}

function Build-And-Install-Qt {
    param(
        [Parameter(Mandatory)][string]$ArchFolder,
        [Parameter(Mandatory)][string]$ArchTag,
        # Optional: no software-OpenGL bundle exists for some targets (arm64).
        [string]$OglSwFile,
        # Extra configure flags, e.g. cross-compilation options.
        [string[]]$ExtraConfigureArgs = @()
    )

    $buildDir = Join-Path $MegaWorkDir "build-$ArchFolder"
    New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
    Set-WorkingDir $buildDir

    $vcvars       = 'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat'
    $configureBat = Join-Path $MegaQtSrcDir 'configure.bat'

    # Logs live under $MegaWorkDir, not $buildDir: $buildDir is deleted by the
    # clean step below once install succeeds, and the logs need to survive
    # that (and stay inspectable after a failure, when it isn't deleted).
    $configureLog = Join-Path $MegaWorkDir "$ArchFolder-configure.log"
    $buildLog     = Join-Path $MegaWorkDir "$ArchFolder-build.log"
    $installLog   = Join-Path $MegaWorkDir "$ArchFolder-install.log"

    $configureArgs = @(
        # Module set mirrors the Linux build (build_minimum.sh), with two
        # platform-driven exceptions: qtwayland is Linux-only so it stays
        # skipped here, and qt5compat is not built on either platform anymore.
        '-submodules', 'qtbase,qtimageformats,qtshadertools,qtsvg,qtdeclarative,qtnetworkauth,qtscxml,qttools,qttranslations,qtlanguageserver,qtquickeffectmaker,qtquick3d,qtquicktimeline'
        '-skip', 'qtmultimedia,qt3d,qtactiveqt,qtcharts,qtcoap,qtconnectivity,qtdatavis3d,qtgraphs,qtwebsockets,qtserialport,qtpositioning,qtlocation,qtwebengine,qtdoc,qtgrpc,qtlottie,qtmqtt,qtopcua,qtquick3dphysics,qtremoteobjects,qtsensors,qtserialbus,qtspeech,qtvirtualkeyboard,qtwebchannel,qtwebview,qtwayland'
        '-disable-deprecated-up-to', '0x060804'
        '-opensource', '-confirm-license'
        '-debug-and-release'
        '-nomake', 'tests'
        '-nomake', 'examples'
        '-schannel'
        '-prefix', (Join-Path $MegaWorkDir $ArchFolder)
        '-qt-zlib'
        '-no-jasper'
        '-qt-libjpeg'
        '-qt-libpng'
        '-qt-freetype'
        '-qt-pcre'
        '-qt-harfbuzz'
        '-force-debug-info'
        '-separate-debug-info'
        '-opengl', 'dynamic'
    ) + $ExtraConfigureArgs

    # Run vcvars + configure + build inside a single child cmd so each
    # architecture gets a clean, isolated MSVC environment that never leaks
    # into this PowerShell session nor accumulates across architectures.
    # A generated batch file sidesteps PowerShell -> cmd quoting pitfalls, and
    # "|| exit /b 1" makes it fail fast on the first non-zero step.
    $batch = @"
@echo off
call "$vcvars" $ArchTag || exit /b 1
call "$configureBat" $($configureArgs -join ' ') > "$configureLog" 2>&1 || exit /b 1
cmake --build . --parallel > "$buildLog" 2>&1 || exit /b 1
rem -debug-and-release + -force-debug-info builds two configs with Ninja
rem Multi-Config; a bare "cmake --install ." would only install the first
rem one (RelWithDebInfo), leaving Debug app builds without Qt debug libs.
cmake --install . --config RelWithDebInfo > "$installLog" 2>&1 || exit /b 1
cmake --install . --config Debug >> "$installLog" 2>&1 || exit /b 1
"@
    $batchFile = Join-Path $buildDir 'mega_build_step.cmd'
    Set-Content -LiteralPath $batchFile -Value $batch -Encoding ascii
    try {
        & cmd.exe /c $batchFile
        $rc = $LASTEXITCODE
    }
    finally {
        Remove-Item -LiteralPath $batchFile -Force -ErrorAction SilentlyContinue
    }
    if ($rc -ne 0) {
        throw "Qt configure/build/install failed for $ArchFolder (exit $rc). " +
              "See $configureLog / $buildLog / $installLog"
    }

    # ---- Clean up the build tree -------------------------------------------
    # Everything downstream needs is under the -prefix install location
    # (Join-Path $MegaWorkDir $ArchFolder); the build tree itself (object
    # files, Ninja state, a second full debug-info copy from
    # -separate-debug-info) is multi-GB per architecture and unneeded once
    # install has copied out its outputs, so free the disk space. Leave
    # $buildDir first -- Windows can't remove a directory that's the current
    # working directory.
    Set-WorkingDir $MegaWorkDir
    Remove-Item -LiteralPath $buildDir -Recurse -Force

    # ---- Install opengl32sw.dll -------------------------------------------
    # Optional: no software-OpenGL bundle exists for some targets (arm64).
    if ($OglSwFile) {
        Invoke-WebRequest -Uri "$MegaQtOglSwUrl/$OglSwFile"          -OutFile $OglSwFile
        Invoke-WebRequest -Uri "$MegaQtOglSwUrl/$MegaQtOglSwShaFile" -OutFile $MegaQtOglSwShaFile

        # The published sums file lists "<hash>  <filename>"; pull our file's hash.
        $shaLine = Select-String -Path $MegaQtOglSwShaFile -SimpleMatch $OglSwFile | Select-Object -First 1
        if (-not $shaLine) { throw "No SHA256 entry for $OglSwFile in $MegaQtOglSwShaFile" }
        $goodSha = (($shaLine.Line -split '\s+') | Where-Object { $_ })[0]

        Test-FileSha256 -Path $OglSwFile -Expected $goodSha

        & 7z x -aoa "-o$(Join-Path $MegaWorkDir "$ArchFolder\bin")" $OglSwFile
        if ($LASTEXITCODE -ne 0) { throw "7z failed to extract $OglSwFile" }
    }

    # Mark this architecture done so a later run with -SkipCompleted can skip it.
    New-Item -ItemType File -Force -Path (Join-Path $MegaWorkDir "$ArchFolder.done") | Out-Null
}

# ---- Fetch, verify, extract, patch ----------------------------------------
New-Item -ItemType Directory -Force -Path $MegaWorkDir | Out-Null
Set-WorkingDir $MegaWorkDir

# Get sources (the archive itself is immutable per version, so only fetch it
# if not already on disk)
if (-not (Test-Path -LiteralPath $MegaSrcArchive)) {
    foreach ($url in $MegaQtSrcUrls) {
        Write-Host "Downloading $url"
        try {
            Invoke-WebRequest -Uri $url -OutFile $MegaSrcArchive
            break
        } catch {
            Write-Host "Download failed: $($_.Exception.Message)"
            Remove-Item -LiteralPath $MegaSrcArchive -Force -ErrorAction SilentlyContinue
        }
    }
    if (-not (Test-Path -LiteralPath $MegaSrcArchive)) {
        throw "Could not download $MegaSrcArchive from: $($MegaQtSrcUrls -join ', ')"
    }
}

# Verify the SHA256 of the downloaded source archive before extracting
Test-FileSha256 -Path $MegaSrcArchive -Expected $MegaSrcSha

# Always re-extract and re-patch, even if $MegaQtSrcDir already exists from a
# previous run: patch files under $MegaPatchesDir can change (new CVE fixes,
# corrections to an existing local patch) between builds, and reusing a
# stale, already-patched tree would silently ship the old, unpatched code.
if (Test-Path -LiteralPath $MegaQtSrcDir) {
    Remove-Item -LiteralPath $MegaQtSrcDir -Recurse -Force
}

# .zip needs only one extraction step (unlike .tar.xz, which unpacks to an
# intermediate .tar that then needs a second pass).
& 7z x -aoa $MegaSrcArchive
if ($LASTEXITCODE -ne 0) { throw "7z failed to extract $MegaSrcArchive" }

Move-Item -LiteralPath $MegaSrcPrefix -Destination $MegaQtSrcDir

# apply patches
#
# TODO: CVE-2026-9499 (qt5compat, QTextCodec::codecForName() OOB read) has no
# patch here. The consolidated diff Qt publishes at
# https://download.qt.io/archive/qt/6.8/CVE-2026-9499-qt5compat-6.8.diff
# is truncated (last hunk header claims 7/7 lines, only 6/6 present -> "corrupt
# patch" from git apply), despite Qt's mailing-list "Update on ..." announcement
# (developement@qt-project.org, 2026-07-31) describing it as fixed. The
# per-commit alternative (Gerrit qt/tqtc-qt5compat changes 725002 then 725112)
# was not reachable either. qt5compat isn't built here anyway (-skip'd), so this
# is low-priority, but recheck download.qt.io/Gerrit access next time patches
# are refreshed. (CVE-2026-101201, also qt5compat, IS in patches/: its two
# diffs apply cleanly to the extracted qt5compat sources, so they are there
# for any build that re-enables the module.)
#
# NOTE: CVE-2026-11573 (qtbase, QDomDocument::toByteArray() stack overflow via
# recursive serialization) is NOT patched here, unlike the other 2026 CVEs.
# Verified by hand on 2026-09-01 against a real, freshly-extracted 6.8.4 tree:
# qdom.cpp already has the fix's saveSubTree()/afterSave() iterative rewrite,
# and the patch's own test fixture (deeply-nested.svg) already exists on disk
# -> already fixed upstream in 6.8.4, applying it just fails with
# "patch does not apply". Recheck if bumping past 6.8.4.
#
# NOTE: CVE-2025-5683 (qtimageformats, ICNS QImage OOB read) is also NOT
# patched here, despite GitHub's advisory (GHSA-5mw2-w8pc-m6p6) stating it's
# affected "6.6.0 through 6.8.4" with the fix only in 6.8.5 -- that range is
# wrong, or at least doesn't match what Qt actually shipped. Verified by hand
# on 2026-09-01: qicnshandler.cpp's isBlockHeaderValid() in a real, freshly-
# extracted, checksum-verified 6.8.4 tree already has the fixed bounds check
# (ICNSBlockHeaderSize <= header.length && header.length <= bound instead of
# the vulnerable qBound() call), so the patch fails with "patch does not
# apply". Trust the actual source over the advisory text.
#
# NOTE: CVE-2025-23050 (qtconnectivity, bluez backend) is also NOT patched
# here. Unlike the two above, this is not confirmed "already fixed": applying
# it by hand on 2026-09-01 against a real 6.8.4 tree failed with "patch does
# not apply" at qlowenergycontroller_bluez.cpp:64, and that area of the file
# looks structurally different from what the patch expects (bit rot from
# unrelated refactoring, not an obvious pre-applied fix). Not investigated
# further since qtconnectivity isn't built here (-skip'd) -- revisit properly
# if this module ever gets built.
#
# NOTE: CVE-2026-13326 (qtconnectivity, published 2026-09-10) is NOT patched
# here either, for the same reason as CVE-2025-23050 above: qtconnectivity
# isn't built (-skip'd), so the vulnerable code never ships. Not investigated
# further; revisit if this module ever gets built.
#
# NOTE: CVE-2026-107457 (qtmqtt, topic alias bounds) is NOT patched: qtmqtt
# isn't built (-skip'd). Revisit if this module ever gets built.
#
# NOTE: CVE-2025-3512, CVE-2025-14575 and CVE-2025-4211 (qtbase) are listed
# for 6.8 on download.qt.io but are already in 6.8.4's sources (verified
# 2026-10-26: their diffs fail as already applied, and the fixed code and
# test fixtures are present). Nothing to apply. Same for the three 6.8.3-era
# qtbase .patch files CVE-2025-5455 (qdataurl.cpp), CVE-2025-5992
# (qcolortransfergeneric_p.h) and CVE-2025-6338 (schannel TLS): verified
# 2026-10-27, each reverse-applies cleanly to a pristine 6.8.4 tree.
Set-WorkingDir $MegaQtSrcDir
$versionPatchDir = Join-Path $MegaPatchesDir $MegaQtVer
if (Test-Path -LiteralPath $versionPatchDir) {
    # One directory per Qt submodule; files are "<order>.<os>.<name>".
    Get-ChildItem -LiteralPath $versionPatchDir -Directory | ForEach-Object {
        $submodule = $_.Name
        Get-ChildItem -LiteralPath $_.FullName -File | Sort-Object Name | ForEach-Object {
            # Apply "all" (every platform) and "win" (Windows-only); skip "macx".
            if ($_.Name -match '^\d\d\.(all|win)\.') {
                # Verify against $MegaPatchSha256 when the upstream filename is
                # listed there; a patch not in the table (e.g. locally-authored)
                # is applied unverified rather than failing the build.
                $remoteName = $_.Name -replace '^\d\d\.(all|win)\.', ''
                $expectedSha = $MegaPatchSha256[$remoteName]
                if ($expectedSha) {
                    Test-FileSha256 -Path $_.FullName -Expected $expectedSha
                } else {
                    Write-Host "No recorded SHA256 for $remoteName; skipping integrity check."
                }

                # Try the default fuzz factor first (exact-ish match); only
                # escalate to a higher one if that fails. A patch that needed
                # --fuzz is logged so drift from upstream stays visible instead
                # of being silently absorbed.
                #
                # --forward is load-bearing, not optional: a multi-hunk/multi-
                # file patch can partially succeed on the first (default-fuzz)
                # attempt and only fail on some hunks; retrying the *same* file
                # at --fuzz=5 then finds the already-applied hunks and reports
                # "Reversed (or previously applied) patch detected!". Without
                # --forward, non-interactive `patch` resolves that prompt by
                # ASSUMING -R and reverse-applying (undoing!) the already-good
                # hunks -- verified by hand on 2026-09-01, it silently reverted
                # a working fix. --forward makes it skip those hunks instead
                # (still exits non-zero and writes a .rej for the ones it
                # skipped, harmless here since we only inspect .rej *after* the
                # final attempt, where a real unresolved hunk will also be
                # there). --batch alongside it just silences unrelated prompts.
                $submoduleDir = Join-Path $MegaQtSrcDir $submodule
                $patchArgs = @('-p1', '-d', $submoduleDir, '-i', $_.FullName, '--forward', '--batch', '--no-backup-if-mismatch')

                Write-Host "Applying $($_.FullName)"
                & $MegaPatchExe @patchArgs
                if ($LASTEXITCODE -ne 0) {
                    Write-Host "Default fuzz failed for $($_.Name); retrying with --fuzz=5"
                    & $MegaPatchExe @patchArgs '--fuzz=5'
                    if ($LASTEXITCODE -ne 0) {
                        $rejects = Get-ChildItem -LiteralPath $submoduleDir -Recurse -Filter '*.rej' -ErrorAction SilentlyContinue
                        throw "patch failed for $($_.FullName) even with --fuzz=5. Rejected: $($rejects.FullName -join ', ')"
                    }
                    Write-Host "Applied $($_.Name) with --fuzz=5 -- needed more tolerance than default, worth a look."
                }
            }
        }
    }
}

# ---- Build the requested architectures -------------------------------------
# Keyed in a fixed [ordered] map (not a plain loop over -Architectures) so x64
# always builds before arm64 regardless of the order the caller listed them
# in: x64 doubles as the host Qt for the arm64 cross-compilation (moc, rcc,
# qsb, ... must run on the x64 build host).
$ArchSpecs = [ordered]@{
    'msvc2022_64' = @{
        ArchTag            = 'amd64'
        OglSwFile          = 'opengl32sw-64-mesa_11_2_2-signed_sha256.7z'
        ExtraConfigureArgs = @()
    }
    'msvc2022_32' = @{
        ArchTag            = 'x86'
        OglSwFile          = 'opengl32sw-32-mesa_11_2_2-signed_sha256.7z'
        ExtraConfigureArgs = @()
    }
    'arm64' = @{
        ArchTag   = 'amd64_arm64'
        # arm64 is a cross build: use the x64-hosted arm64 toolchain, the
        # arm64 mkspec and the freshly installed x64 Qt as host. No
        # opengl32sw bundle is published for arm64 (an arm64 process could
        # not load an x86 DLL anyway), so OglSwFile stays unset.
        OglSwFile          = $null
        ExtraConfigureArgs = @(
            '-platform', 'win32-arm64-msvc'
            '-qt-host-path', (Join-Path $MegaWorkDir 'msvc2022_64')
        )
    }
}

# arm64 needs a real (built-this-run or previously-completed) msvc2022_64 to
# cross-compile against; catch a missing host up front rather than failing
# deep into the arm64 configure step.
if ($Architectures -contains 'arm64' -and $Architectures -notcontains 'msvc2022_64') {
    $x64Marker = Join-Path $MegaWorkDir 'msvc2022_64.done'
    if (-not (Test-Path -LiteralPath $x64Marker)) {
        throw "arm64 requires msvc2022_64 as its host toolchain, but msvc2022_64 is " +
              "not in -Architectures for this run and has no completion marker " +
              "($x64Marker) from a previous one. Build msvc2022_64 first."
    }
}

foreach ($arch in $ArchSpecs.Keys) {
    if ($Architectures -notcontains $arch) {
        Write-Host "Skipping $arch (not requested via -Architectures)."
        continue
    }

    $doneMarker = Join-Path $MegaWorkDir "$arch.done"
    if ($SkipCompleted -and (Test-Path -LiteralPath $doneMarker)) {
        Write-Host "Skipping ${arch}: already completed (-SkipCompleted, marker at $doneMarker)."
        continue
    }

    $spec = $ArchSpecs[$arch]
    $buildArgs = @{ ArchFolder = $arch; ArchTag = $spec.ArchTag }
    if ($spec.OglSwFile) { $buildArgs.OglSwFile = $spec.OglSwFile }
    if ($spec.ExtraConfigureArgs.Count -gt 0) { $buildArgs.ExtraConfigureArgs = $spec.ExtraConfigureArgs }

    Build-And-Install-Qt @buildArgs
}
