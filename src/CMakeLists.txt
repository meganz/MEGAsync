## Load targets

# Load MEGA Desktop app project

if(ENABLE_DESKTOP_APP OR ENABLE_DESKTOP_UPDATE_GEN)
    if(ENABLE_QT_BINDINGS)
        # Find Qt before loading the SDK: its Qt bindings then use the same Qt as the app.
        find_package(Qt6 6.8 REQUIRED COMPONENTS Core)
    endif()
    add_subdirectory(MEGASync/mega)
endif()

if(ENABLE_DESKTOP_APP)
    add_subdirectory(MEGASync)
endif()

if(ENABLE_DESKTOP_UPDATE_GEN)
    add_subdirectory(MEGAUpdateGenerator)
endif()

if(ENABLE_DESKTOP_UPDATER)
    add_subdirectory(MEGAUpdater)
endif()

if(ENABLE_EXPLORER_EXT)
    set(MEGA_DESKTOP_APP_VER ${PROJECT_VERSION})
    add_subdirectory(MEGAShellExt)
endif()

if(ENABLE_FINDER_EXT)
    # add_subdirectory(MEGAShellExtFinder)
endif()

if(ENABLE_LINUX_EXT)
    add_subdirectory(MEGAShellExtDolphin)
    add_subdirectory(MEGAShellExtNautilus)
    add_subdirectory(MEGAShellExtThunar)
    add_subdirectory(MEGAShellExtNemo)
endif()

if (ENABLE_DESIGN_TOKENS_IMPORTER)
    add_subdirectory(DesignTokensImporter)
endif()

if (ENABLE_DESKTOP_APP_TESTS)
    add_subdirectory(MEGAAutoTests)
endif()
