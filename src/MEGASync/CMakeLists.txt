#
# MEGA Desktop App
#

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Core Gui Network Qml Quick QuickControls2 QuickWidgets Svg LinguistTools StateMachine)
# Private module targets (Qt6::GuiPrivate) have their own packages since Qt 6.9,
# and Qt 6.10 no longer defines them through the public ones.
if(USE_QT_PRIVATE_API AND Qt6_VERSION VERSION_GREATER_EQUAL 6.9)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

# Enable modern Qt CMake policies (modern QML modules, /qt/qml resource prefix, etc.)
# and AUTOMOC/AUTOUIC. Must come before the targets so they pick these up on creation.
# On Linux it also appends $ORIGIN entries to CMAKE_INSTALL_RPATH, after the absolute
# /opt/megasync/lib set in desktopapp_configuration.cmake. They are redundant (the
# libraries are only ever installed there) and rpm's check-rpaths rejects $ORIGIN
# after other entries (QA_RPATHS 0x0008), so keep the project's own RPATH.
set(_mega_install_rpath "${CMAKE_INSTALL_RPATH}")
qt_standard_project_setup(REQUIRES 6.8)
set(CMAKE_INSTALL_RPATH "${_mega_install_rpath}")
unset(_mega_install_rpath)

if (WIN32)
    qt_add_executable(MEGAsync WIN32)
elseif (APPLE)
    qt_add_executable(MEGAsync MACOSX_BUNDLE)
else()
    qt_add_executable(MEGAsync)
    set_target_properties(MEGAsync PROPERTIES OUTPUT_NAME "megasync")
    # Keep the symbols of the statically linked third-party libraries (libjpeg-turbo,
    # zlib, libpng, FreeType, OpenSSL, curl...) out of the dynamic symbol table.
    # Symbols exported by the executable take precedence over those of shared
    # libraries, so the system Qt libraries and plugins would otherwise be bound to
    # our bundled copies. When the versions differ this crashes (e.g. Qt's JPEG
    # plugin built against libjpeg.so.8 calling into our libjpeg API 62).
    target_link_options(MEGAsync PRIVATE LINKER:--exclude-libs,ALL)
endif()

set(MEGA_DESKTOP_APP_HEADERS
    BlockingStageProgressController.h
    CommonMessages.h
    EventUpdater.h
    FolderTransferEvents.h
    FolderTransferListener.h
    MegaApplication.h
    ScaleFactorCalculator.h
    ScanStageController.h
    TransferQuota.h
    UserAlertTimedClustering.h
    drivedata.h
)

set(MEGA_DESKTOP_APP_SOURCES
    BlockingStageProgressController.cpp
    CommonMessages.cpp
    EventUpdater.cpp
    FolderTransferListener.cpp
    MegaApplication.cpp
    ScaleFactorCalculator.cpp
    ScanStageController.cpp
    TransferQuota.cpp
    UserAlertTimedClustering.cpp
    drivedata.cpp
    main.cpp
)

if (USE_QT_PRIVATE_API)
    list(APPEND MEGA_DESKTOP_APP_HEADERS ScaleFactorManager.h)
    list(APPEND MEGA_DESKTOP_APP_SOURCES ScaleFactorManager.cpp)
endif()

if (UNIX AND NOT APPLE)
    # Used instead of ScaleFactorManager without USE_QT_PRIVATE_API, always built
    list(APPEND MEGA_DESKTOP_APP_HEADERS ScaleFactorProbe.h)
    list(APPEND MEGA_DESKTOP_APP_SOURCES ScaleFactorProbe.cpp)
endif()

if (WIN32)
    set(RESOURCE_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/icon.rc
        ${CMAKE_CURRENT_SOURCE_DIR}/config.rc
    )
elseif (APPLE)
    set(RESOURCE_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/app.icns
        ${CMAKE_CURRENT_SOURCE_DIR}/appicon32.tiff
        ${CMAKE_CURRENT_BINARY_DIR}/Resources_common.rcc
        ${CMAKE_CURRENT_BINARY_DIR}/Resources_qml.rcc
        ${CMAKE_CURRENT_BINARY_DIR}/Resources_light.rcc
        ${CMAKE_CURRENT_BINARY_DIR}/Resources_dark.rcc
    )

    set_target_properties(MEGAsync PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info_MEGA.plist
        # Apple requires three components for the user-visible version; the full
        # four-component product version (including the RC) goes in CFBundleVersion.
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        RESOURCE "${RESOURCE_FILES}"
    )
endif()

target_sources(MEGAsync
    PRIVATE
    ${MEGA_DESKTOP_APP_HEADERS}
    ${MEGA_DESKTOP_APP_SOURCES}
    ${RESOURCE_FILES}
)

# AUTOMOC and AUTOUIC are enabled by qt_standard_project_setup(). Keep AUTORCC
# off: the .qrc files listed as sources are built externally into .rcc binaries
# (qt_add_binary_resources) and must not also be compiled into the executable.
set_target_properties(MEGAsync
    PROPERTIES
    AUTORCC OFF
)

qt_create_translation(QM_OUTPUT ${CMAKE_CURRENT_SOURCE_DIR} gui/translations/translation.source.ts
    OPTIONS -locations none -no-ui-lines -no-obsolete)

# Generate ts files before MEGAsync is compiled
add_custom_target(generate_ts DEPENDS ${QM_OUTPUT})
add_dependencies(MEGAsync generate_ts)

target_include_directories(MEGAsync PRIVATE ${CMAKE_CURRENT_LIST_DIR})

set(ExecutableTarget MEGAsync)

include(control/control.cmake)
include(gui/gui.cmake)
include(notifications/notifications.cmake)
include(platform/platform.cmake)
include(qtlockedfile/qtlockedfile.cmake)
include(stalled_issues/stalledissues.cmake)
include(node_selector/nodeselector.cmake)
include(syncs/syncs.cmake)
include(transfers/transfers.cmake)
include(UserAttributesRequests/userattributesrequests.cmake)

target_compile_definitions(MEGAsync
    PUBLIC
    QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII
    $<$<CONFIG:Debug>:LOG_TO_STDOUT LOG_TO_LOGGER CREATE_COMPATIBLE_MINIDUMPS>
    $<$<BOOL:${WIN32}>:PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE>
    $<$<BOOL:${ENABLE_ISOLATED_GFX}>:ENABLE_SDK_ISOLATED_GFX>
    $<$<BOOL:${USE_BREAKPAD}>:USE_BREAKPAD>
    $<$<BOOL:${USE_QT_PRIVATE_API}>:USE_QT_PRIVATE_API>
)

# Load and link needed libraries for the Desktop App target
if(USE_BREAKPAD)
    find_package(unofficial-breakpad CONFIG REQUIRED)

    if(NOT DEFINED CACHE{CRASH_BACKEND_URL})
        set(CRASH_BACKEND_URL "" CACHE STRING "Crash backend URL")
    endif()
    if(DEFINED ENV{MEGA_CRASH_BACKEND_URL} AND NOT "$ENV{MEGA_CRASH_BACKEND_URL}" STREQUAL "")
        set(CRASH_BACKEND_URL "$ENV{MEGA_CRASH_BACKEND_URL}" CACHE STRING "Crash backend URL" FORCE)
    endif()
    if("${CRASH_BACKEND_URL}" STREQUAL "")
        message(WARNING "CRASH_BACKEND_URL is empty. Crash reporting may not function correctly.")
    endif()
    target_compile_definitions(MEGAsync PRIVATE CRASH_BACKEND_URL="${CRASH_BACKEND_URL}")

    message(STATUS "Breakpad added")
endif()

message(STATUS "Building the MEGA Desktop App with Qt v${Qt6_VERSION} from ${Qt6_DIR}")

target_link_libraries(MEGAsync
    PUBLIC
    MEGA::SDKlib
    MEGA::SDKQtBindings
    $<$<BOOL:${UNIX}>:Qt6::Svg>
    $<$<BOOL:${USE_BREAKPAD}>:unofficial::breakpad::libbreakpad>
    $<$<BOOL:${USE_BREAKPAD}>:unofficial::breakpad::libbreakpad_client>
    Qt6::Widgets
    Qt6::Core
    Qt6::Gui
    $<$<BOOL:${USE_QT_PRIVATE_API}>:Qt6::GuiPrivate> # QHighDpiScaling, used by ScaleFactorManager
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickWidgets
    Qt6::StateMachine
)

## Adjust compilation flags for warnings and errors ##
target_platform_compile_options(
    TARGET MEGAsync
    WINDOWS /W4
            /wd4201 # nameless struct/union (nonstandard)
            /wd4458 # identifier hides class member
            /wd4100 # unreferenced formal parameter
            /wd4456 # declaration hides previous local declaration
            /we4800 # Implicit conversion from 'type' to bool. Possible information loss
            /wd4702 # Unreachable code
    UNIX $<$<CONFIG:Debug>:-ggdb3> -Wall -Wextra -Wconversion -Wno-unused-parameter -D__STDC_FORMAT_MACROS
)

if (ENABLE_DESKTOP_APP_WERROR)
    target_platform_compile_options(
        TARGET MEGAsync
        WINDOWS /WX
        UNIX  $<$<CONFIG:Debug>: -Werror
                                 -Wno-error=deprecated-declarations> # Kept as a warning, do not promote to error.
    )
endif()

# Install MEGAsync binary, dynamic libraries and, if needed, deploy Qt dependencies.
if (UNIX AND NOT APPLE)

    install(TARGETS MEGAsync RUNTIME) # In CMAKE_INSTALL_LIBDIR directory

    # Install GFX worker if needed
    if(TARGET gfxworker)
        install(TARGETS gfxworker RUNTIME) # In CMAKE_INSTALL_LIBDIR directory
    endif()

    set(vcpkg_lib_folder "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>lib/")

    install(DIRECTORY "${vcpkg_lib_folder}"
        TYPE LIB # In CMAKE_INSTALL_LIBDIR directory
        FILES_MATCHING
        PATTERN "*.so*"
        PATTERN "manual-link" EXCLUDE
        PATTERN "pkgconfig" EXCLUDE
    )

    if(DEPLOY_QT_LIBRARIES)
        include(desktopapp_deploy_qt)
    endif()

endif()

# Amend manifest to tell Windows that the application is DPI aware (needed for Windows 10 and up)
if (MSVC)
    add_custom_command(
        TARGET MEGAsync
        POST_BUILD
        COMMAND "mt.exe" -manifest \"${CMAKE_CURRENT_SOURCE_DIR}\\MEGAsync.exe.manifest\" -inputresource:\"$<TARGET_FILE:MEGAsync>\"\;\#1 -outputresource:\"$<TARGET_FILE:MEGAsync>\"\;\#1
        COMMENT "Adding display aware manifest..."
    )
endif()

if (CMAKE_HOST_APPLE)
    add_custom_command(
            TARGET MEGAsync
            POST_BUILD
            COMMAND xcrun actool --compile "$<TARGET_FILE_DIR:MEGAsync>/../Resources" --include-all-app-icons --enable-on-demand-resources NO --enable-icon-stack-fallback-generation NO --platform macosx --minimum-deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET} "${CMAKE_CURRENT_SOURCE_DIR}/gui/images/MEGA_icon.icon"
            COMMENT "Building Assets.car in Resources..."
            )
endif()

# Copy GFX worker if needed
if(TARGET gfxworker)
    set_target_properties(gfxworker PROPERTIES OUTPUT_NAME "mega-desktop-app-gfxworker")
    if (UNIX AND NOT APPLE)
        # Same as for MEGAsync above: the worker loads the system libtiff, which would
        # otherwise be bound to our bundled libjpeg-turbo, zlib, zstd, libdeflate and WebP.
        target_link_options(gfxworker PRIVATE LINKER:--exclude-libs,ALL)
    endif()
    add_custom_command(
        TARGET MEGAsync POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gfxworker> $<TARGET_FILE_DIR:MEGAsync>
        COMMENT "Copying gfxworker for MEGAsync."
    )
endif()

