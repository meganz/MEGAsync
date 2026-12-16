cmake_minimum_required(VERSION 3.18)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Core Gui Network Qml Quick QuickWidgets Svg StateMachine)
# Private module targets (Qt6::GuiPrivate) have their own packages since Qt 6.9,
# and Qt 6.10 no longer defines them through the public ones.
if(USE_QT_PRIVATE_API AND Qt6_VERSION VERSION_GREATER_EQUAL 6.9)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

find_package(Catch2 REQUIRED)
find_package(TrompeLoeil REQUIRED)

#-------------- MEGA Sync unit tests --------------------

add_executable(UnitTests)

set_target_properties(UnitTests
    PROPERTIES
    AUTOUIC ON # Activates the User Interface Compiler generator for Qt.
    AUTOMOC ON # Activates the meta-object code generator for Qt.
)

target_compile_definitions(UnitTests
    PUBLIC
    $<$<BOOL:${WIN32}>:PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE>
    $<$<BOOL:${ENABLE_ISOLATED_GFX}>:ENABLE_SDK_ISOLATED_GFX>
    $<$<BOOL:${USE_BREAKPAD}>:USE_BREAKPAD>
    $<$<BOOL:${USE_QT_PRIVATE_API}>:USE_QT_PRIVATE_API>
)
target_platform_compile_options(TARGET UnitTests UNIX -D__STDC_FORMAT_MACROS)

# Binary fixtures read at run time (see control/RegistryHiveReaderTests.cpp).
target_compile_definitions(UnitTests PRIVATE UNIT_TESTS_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

set(UNIT_TEST_FILES
    AllMegaIncludes.h
    main.cpp
    MegaCatchReporter.cpp MegaCatchReporter.h
    MegaCatchReporterUtilities.cpp MegaCatchReporterUtilities.h
    StringConversions.h
    TestSingletons.h
    control/ConnectivityMonitorTests.cpp
    control/LocalFileFolderAttributesTests.cpp
    control/TransferBatchTests.cpp
    control/TransferRemainingTimeTests.cpp
    control/RegistryHiveReaderTests.cpp
    control/UpdateTaskTests.cpp
    control/UtilitiesTests.cpp
    platform/PlatformTests.cpp
    platform/WindowsAclTestUtils.h
    syncs/control/MegaIgnoreManagerTests.cpp
    syncs/control/SyncControllerTests.cpp
    gui/user_messages/FakeUserMessages.h
    gui/user_messages/NotificationExpirationTimerTests.cpp
    gui/user_messages/NotificationItemTests.cpp
    gui/user_messages/UserMessageCacheManagerTests.cpp
    gui/user_messages/UserMessageModelTests.cpp
    gui/ScreenCaptureDetectorTests.cpp
    gui/ScreenCaptureStabilityTests.cpp
    gui/ScreenCaptureRetryTests.cpp
    gui/ScreenshotUploaderTests.cpp
    ScaleFactorCalculatorTests.cpp
    stalled_issues/IgnoredStalledIssueTests.cpp
    syncs/MegaIgnoreManagerTests.cpp
    syncs/MegaIgnoreRulesTests.cpp
)

if(USE_QT_PRIVATE_API)
    list(APPEND UNIT_TEST_FILES ScaleFactorManagerTests.cpp)
endif()

if(UNIX AND NOT APPLE)
    list(APPEND UNIT_TEST_FILES ScaleFactorProbeTests.cpp)
endif()

if(USE_BREAKPAD)
    find_package(unofficial-breakpad CONFIG REQUIRED)

    set(CRASH_BACKEND_URL "$ENV{MEGA_CRASH_BACKEND_URL}" CACHE STRING "Crash backend URL")
    target_compile_definitions(UnitTests PRIVATE CRASH_BACKEND_URL="${CRASH_BACKEND_URL}")

    message(STATUS "Breakpad added")
endif()


set_property(TARGET UnitTests
    PROPERTY AUTOUIC_SEARCH_PATHS
    ${MegaSyncDir}/gui/linux ${MegaSyncDir}/gui/node_selector/gui/linux ${MegaSyncDir}/gui/ui ${MegaSyncDir}/gui
)

target_sources(UnitTests
    PRIVATE
    ${UNIT_TEST_FILES}
    ${MEGA_DESKTOP_APP_SOURCES}
)

set(ExecutableTarget UnitTests)
set(DontUseResources ON)

include(${MegaSyncDir}/control/control.cmake)
include(${MegaSyncDir}/gui/gui.cmake)
include(${MegaSyncDir}/syncs/syncs.cmake)
include(${MegaSyncDir}/platform/platform.cmake)
include(${MegaSyncDir}/transfers/transfers.cmake)
include(${MegaSyncDir}/stalled_issues/stalledissues.cmake)
include(${MegaSyncDir}/node_selector/nodeselector.cmake)
include(${MegaSyncDir}/notifications/notifications.cmake)
include(${MegaSyncDir}/UserAttributesRequests/userattributesrequests.cmake)

target_link_libraries(UnitTests
    PRIVATE
    trompeloeil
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
    Qt6::QuickWidgets
    Qt6::StateMachine
    Catch2::Catch2
    )

target_include_directories(UnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ../3rdparty ${MegaSyncDir})

if (WIN32)
    # Pins the shell dispatcher pipe name contract shared with the shell extension
    # (src/common/win). The include dir comes with platform.cmake above.
    target_sources(UnitTests PRIVATE platform/ShellDispatcherPipeTests.cpp)
    # The Start Menu shortcut that carries the app's identity, for toasts and the taskbar
    target_sources(UnitTests PRIVATE platform/WinToastShellLinkTests.cpp)
    # The shell extension's installation folder permissions, dependency-free, compiled here too
    target_sources(UnitTests PRIVATE
        platform/InstallFolderAclTests.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../../MEGAShellExt/ModernShellContextMenu/utilities/InstallFolderAcl.cpp)
endif()
