#
# MEGA Desktop app project specific options
#

if(WIN32)
    option(ENABLE_EXPLORER_EXT "desc" ON)
    option(ENABLE_DESKTOP_UPDATER "Enable desktop updater tool build" ON)
elseif(APPLE)
    option(ENABLE_FINDER_EXT "desc" ON)
    option(ENABLE_DESKTOP_UPDATER "Enable desktop updater tool build" ON)
else()
    #LINUX
    option(ENABLE_LINUX_EXT "desc" OFF)
    option(ENABLE_DESKTOP_UPDATER "Enable desktop updater tool build" OFF)
    option(DEPLOY_QT_LIBRARIES "Deploy Qt libraries with MEGAsync during the install phase" OFF)
    # Ties the binary to the exact Qt version it was built with: not used in the Linux packages
    option(USE_QT_PRIVATE_API "Use the private API of Qt (ScaleFactorManager)" OFF)
endif()

if(WIN32)
    set(USE_QT_PRIVATE_API ON)
endif()

option(ENABLE_DESKTOP_APP "Enable desktop app build" ON)
option(ENABLE_DESKTOP_UPDATE_GEN "Enable desktop update generator tool" ON)

option(ENABLE_DESKTOP_APP_WERROR "Enable warnings as errors" ON)
option(ENABLE_DESIGN_TOKENS_IMPORTER "Enable design tokens importer tool" OFF)
option(ENABLE_DESKTOP_APP_TESTS "Enable Desktop app Automated tests" OFF)

if(WIN32 AND CMAKE_GENERATOR_PLATFORM MATCHES "ARM64")
    option(USE_BREAKPAD "Enable Usage of breakpad" OFF)
else()
    option(USE_BREAKPAD "Enable Usage of breakpad" ON)
endif()


# MEGAsdk options
# Configure MEGAsdk specific options for MEGAchat and then load the rest of MEGAsdk configuration
if (ENABLE_DESKTOP_APP)
    set(USE_LIBUV ON) # Used by the Qt Desktop App: Includes the library and turns on internal web and ftp server functionality in the SDK.
    set(ENABLE_LOG_PERFORMANCE ON)
    set(ENABLE_QT_BINDINGS ON)
    set(ENABLE_ISOLATED_GFX ON)
    set(ENABLE_MEDIA_FILE_METADATA ON)
endif()

include(sdklib_options)

