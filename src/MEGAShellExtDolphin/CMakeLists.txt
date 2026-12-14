cmake_minimum_required(VERSION 3.16.0)

project(megasync-plugin)

# KDE Frameworks version to build for: unless given, 6 when its KIO is installed, otherwise 5
if(NOT KF_VER)
    find_package(KF6KIO QUIET CONFIG)
    if(KF6KIO_FOUND)
        set(KF_VER 6)
    else()
        set(KF_VER 5)
    endif()
endif()
message(STATUS "Building for KDE Frameworks ${KF_VER}")

set(CMAKE_AUTOMOC ON)

set(MEGA_PLUGIN_OVERLAY_SOURCES
    megasync-plugin-common.h
    megasync-plugin-overlay.cpp
)

set(MEGA_PLUGIN_SOURCES
    megasync-plugin-common.h
    megasync-plugin.h
    megasync-plugin.cpp
)

# Qt has the same major version as KDE Frameworks
find_package(Qt${KF_VER} REQUIRED CONFIG COMPONENTS
    Core
    Network
)

# ECM setup
find_package(ECM ${KF_VER} REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs${KF_VER})
find_package(KF${KF_VER} REQUIRED COMPONENTS
    KIO
)
include(KDECMakeSettings NO_POLICY_SCOPE)
include(KDECompilerSettings NO_POLICY_SCOPE)

#---OVERLAY PLUGIN---
set(MEGA_OVERLAYICON_PLUGIN megasync-overlay-plugin)
kcoreaddons_add_plugin(${MEGA_OVERLAYICON_PLUGIN}
    SOURCES ${MEGA_PLUGIN_OVERLAY_SOURCES}
    INSTALL_NAMESPACE "kf${KF_VER}/overlayicon"
)

target_link_libraries(${MEGA_OVERLAYICON_PLUGIN} PRIVATE
    Qt${KF_VER}::Network
    KF${KF_VER}::KIOCore
    KF${KF_VER}::KIOWidgets
)

#---- ICONS ----
set(HICOLOR_INSTALL_DIR ${KDE_INSTALL_FULL_ICONDIR}/hicolor)
foreach(SIZE 32x32 64x64)
    install(DIRECTORY data/emblems/${SIZE}/ DESTINATION ${HICOLOR_INSTALL_DIR}/${SIZE}/emblems)
endforeach()

#---ACTION PLUGIN---
set(MEGA_PLUGIN megasync-plugin)
kcoreaddons_add_plugin(${MEGA_PLUGIN}
    SOURCES ${MEGA_PLUGIN_SOURCES}
    INSTALL_NAMESPACE "kf${KF_VER}/kfileitemaction"
)
target_link_libraries(${MEGA_PLUGIN} PRIVATE
    Qt${KF_VER}::Network
    KF${KF_VER}::KIOCore
    KF${KF_VER}::KIOWidgets
    KF${KF_VER}::KIOFileWidgets
)
