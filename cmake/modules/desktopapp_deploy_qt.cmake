# Guess the Qt installation path based on the Qt6_DIR path (<qt prefix>/lib/cmake/Qt6).
string(REGEX REPLACE "/lib/[^ ]*" "" DEPLOY_QT_LIBRARIES_PATH "${Qt6_DIR}")
if(NOT DEPLOY_QT_LIBRARIES_PATH OR DEPLOY_QT_LIBRARIES_PATH STREQUAL "${Qt6_DIR}")
    message(FATAL_ERROR "Path to deploy the Qt libraries not found. Qt dir path used as base: ${Qt6_DIR}")
else()
    message(STATUS "Qt libraries to be deployed: \"${DEPLOY_QT_LIBRARIES_PATH}\"")
endif()

# Note: Qt6 is built as "relocatable", so the deployed libraries resolve the Qt
# prefix relative to libQt6Core.so location: plugins and QML modules are found
# automatically in the "plugins" and "qml" directories next to "lib".

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/lib/"
    TYPE LIB # In CMAKE_INSTALL_LIBDIR directory
    FILES_MATCHING
    # Direct linkage
    PATTERN "libQt6Core.so*"
    PATTERN "libQt6Gui.so*"
    PATTERN "libQt6Widgets.so*"
    PATTERN "libQt6Network.so*"
    PATTERN "libQt6Xml.so*"
    PATTERN "libQt6DBus.so*"
    PATTERN "libQt6Svg.so*"
    PATTERN "libQt6Qml.so*"
    PATTERN "libQt6Quick.so*"
    PATTERN "libQt6QuickWidgets.so*"
    PATTERN "libQt6StateMachine.so*"
    # QML engine runtime
    PATTERN "libQt6QmlMeta.so*"
    PATTERN "libQt6QmlModels.so*"
    PATTERN "libQt6QmlWorkerScript.so*"
    PATTERN "libQt6OpenGL.so*"
    # Quick Controls / Templates / Layouts / Dialogs stack
    PATTERN "libQt6QuickControls2.so*"
    PATTERN "libQt6QuickControls2Impl.so*"
    PATTERN "libQt6QuickControls2Basic.so*"
    PATTERN "libQt6QuickControls2BasicStyleImpl.so*"
    PATTERN "libQt6QuickControls2Fusion.so*"
    PATTERN "libQt6QuickControls2FusionStyleImpl.so*"
    PATTERN "libQt6QuickTemplates2.so*"
    PATTERN "libQt6QuickLayouts.so*"
    PATTERN "libQt6QuickShapes.so*"
    PATTERN "libQt6QuickEffects.so*"
    PATTERN "libQt6QuickDialogs2.so*"
    PATTERN "libQt6QuickDialogs2QuickImpl.so*"
    PATTERN "libQt6QuickDialogs2Utils.so*"
    PATTERN "libQt6LabsFolderListModel.so*" # Used by QtQuick.Dialogs non-native fallback
    PATTERN "libQt6QuickTimeline.so*" # Backs the QtQuick/Timeline QML module deployed below
    PATTERN "libQt6QuickTimelineBlendTrees.so*"
    # Platform plugins backing libraries
    PATTERN "libQt6XcbQpa.so*"
    PATTERN "libQt6WaylandClient.so*"
    PATTERN "libQt6WaylandEglClientHwIntegration.so*"
    PATTERN "libQt6WlShellIntegration.so*"
    REGEX "/cmake|/metatypes|/pkgconfig" EXCLUDE
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/platforms/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/platforms"
    FILES_MATCHING
    PATTERN "libqxcb.so*"
    PATTERN "libqwayland-generic.so*"
    PATTERN "libqwayland-egl.so*"
    PATTERN "libqvnc.so*"
    PATTERN "libqoffscreen.so*"
    PATTERN "libqminimal.so*"
    PATTERN "libqlinuxfb.so*"
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/platforminputcontexts/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/platforminputcontexts"
    FILES_MATCHING
    PATTERN "libibusplatforminputcontextplugin.so*"
    PATTERN "libcomposeplatforminputcontextplugin.so*"
)

# Platform theme integration (dark mode, native dialogs) through xdg-desktop-portal.
# libqgtk3.so is intentionally not deployed: it would add a hard dependency on GTK3.
install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/platformthemes/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/platformthemes"
    FILES_MATCHING
    PATTERN "libqxdgdesktopportal.so*"
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/imageformats/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/imageformats"
    FILES_MATCHING
    PATTERN "libqwebp.so*"
    PATTERN "libqwbmp.so*"
    PATTERN "libqtiff.so*"
    PATTERN "libqtga.so*"
    PATTERN "libqsvg.so*"
    PATTERN "libqjpeg.so*"
    PATTERN "libqico.so*"
    PATTERN "libqicns.so*"
    PATTERN "libqgif.so*"
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/iconengines/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/iconengines"
    FILES_MATCHING
    PATTERN "libqsvgicon.so*"
)

# TLS backends: without them QSslSocket has no working backend (replaces Qt5 openssl linkage)
install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/tls/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/tls"
    FILES_MATCHING
    PATTERN "libqopensslbackend.so*"
    PATTERN "libqcertonlybackend.so*"
)

# Replaces the Qt5 "bearer" plugins
install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/networkinformation/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/networkinformation"
    FILES_MATCHING
    PATTERN "libqnetworkmanager.so*"
    PATTERN "libqglib.so*"
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/xcbglintegrations/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/xcbglintegrations"
    FILES_MATCHING
    PATTERN "libqxcb-glx-integration.so*"
    PATTERN "libqxcb-egl-integration.so*"
)

# Wayland client support (Qt may pick the wayland platform in Wayland sessions)
install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/wayland-decoration-client/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/wayland-decoration-client"
    FILES_MATCHING
    PATTERN "*.so*"
)

# libvulkan-server.so is excluded to avoid adding a dependency on libvulkan
install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/wayland-graphics-integration-client/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/wayland-graphics-integration-client"
    FILES_MATCHING
    PATTERN "libqt-plugin-wayland-egl.so*"
    PATTERN "libshm-emulation-server.so*"
    PATTERN "libdmabuf-server.so*"
    PATTERN "libdrm-egl-server.so*"
)

install(DIRECTORY "${DEPLOY_QT_LIBRARIES_PATH}/plugins/wayland-shell-integration/"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../plugins/wayland-shell-integration"
    FILES_MATCHING
    PATTERN "*.so*"
)

# QML modules. QtQml.StateMachine and QtQml.XmlListModel are not used by the app.
install(DIRECTORY
    "${DEPLOY_QT_LIBRARIES_PATH}/qml/QtQml"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../qml"
    REGEX "/QtQml/StateMachine" EXCLUDE
    REGEX "/QtQml/XmlListModel" EXCLUDE
    REGEX "\\.debug$" EXCLUDE
    REGEX "\\.qmlc$" EXCLUDE
)

# QtQuick QML tree, without the unused Controls styles and modules
install(DIRECTORY
    "${DEPLOY_QT_LIBRARIES_PATH}/qml/QtQuick"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../qml"
    REGEX "/Controls/Material" EXCLUDE
    REGEX "/Controls/Universal" EXCLUDE
    REGEX "/Controls/Imagine" EXCLUDE
    REGEX "/Controls/FluentWinUI3" EXCLUDE
    REGEX "/Controls/designer" EXCLUDE
    REGEX "/QtQuick/NativeStyle" EXCLUDE
    REGEX "/QtQuick/Particles" EXCLUDE
    REGEX "/QtQuick/VectorImage" EXCLUDE
    REGEX "/QtQuick/tooling" EXCLUDE
    REGEX "\\.debug$" EXCLUDE
    REGEX "\\.qmlc$" EXCLUDE
)

# Used by the QtQuick.Dialogs non-native fallback implementation
install(DIRECTORY
    "${DEPLOY_QT_LIBRARIES_PATH}/qml/Qt/labs/folderlistmodel"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/../qml/Qt/labs"
    REGEX "\\.debug$" EXCLUDE
    REGEX "\\.qmlc$" EXCLUDE
)
