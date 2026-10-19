# MEGAsync QML modules (modern Qt 6 CMake API).
#
# Each directory that used to ship a hand-written `qmldir` becomes a STATIC
# qt_add_qml_module target. CMake generates the qmldir (singletons are detected
# from `pragma Singleton`), compiles the QML with qmlcachegen and embeds the
# resources under :/qt/qml/<URI>/. The module and its generated plugin are linked
# into the MEGAsync executable; qt_import_qml_plugins() keeps their auto
# registration from being stripped by the linker.

include_guard(GLOBAL)

# Directory of this file (gui/qml), captured so the helper can locate module
# sources regardless of the scope it is called from.
set(MEGA_QML_ROOT "${CMAKE_CURRENT_LIST_DIR}")

# add_mega_qml_module(URI <module.uri> DIR <relative-dir> [DEPENDS <module.uri>...])
#
# Builds a QML module from every *.qml file in DIR (relative to gui/qml,
# non-recursive, so nested modules such as common/themes data files and
# onboard/syncs_types are excluded).
#
# DEPENDS lists the other MEGA QML modules imported by this module's QML files.
# Each entry is translated to the QTP0005 `DEPENDENCIES TARGET` form, which
# derives the URI and import path from the dependency's metadata so that
# qmllint/qmlls/qmlcachegen can resolve cross-module types. That form requires
# the dependency target to already exist, so modules must be declared in
# dependency order.
#
# Import cycles must NOT be declared: qt_add_qml_module turns every dependency
# (even the plain-URI form) into add_dependencies() at generate time, and the
# resulting cycle lands on the generated autogen UTILITY targets, where CMake
# forbids it ("Cyclic dependencies are allowed only among static libraries").
# Omitting a back-edge is harmless for tooling: all modules share the same
# import root (qml_modules/), which the module's remaining dependencies
# already put on its import path.
function(add_mega_qml_module)
    cmake_parse_arguments(M "" "URI;DIR" "DEPENDS" ${ARGN})

    file(GLOB _qml_files CONFIGURE_DEPENDS "${MEGA_QML_ROOT}/${M_DIR}/*.qml")

    # For each globbed file (absolute path):
    #  - QT_RESOURCE_ALIAS: its file name, so qt_add_qml_module can place it under
    #    the module's resource path (every module directory is flat).
    #  - QT_QML_SINGLETON_TYPE: set when the file declares `pragma Singleton`, so
    #    the generated qmldir marks it as a singleton. The CMake qmldir generator
    #    does not read the pragma itself, so this property is required.
    foreach(_qml_file IN LISTS _qml_files)
        get_filename_component(_qml_name "${_qml_file}" NAME)
        set_source_files_properties("${_qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${_qml_name}")

        file(STRINGS "${_qml_file}" _singleton_pragma REGEX "^[ \t]*pragma[ \t]+Singleton")
        if(_singleton_pragma)
            set_source_files_properties("${_qml_file}" PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
        endif()
    endforeach()

    string(REPLACE "." "_" _tgt "megaqml_${M_URI}")
    string(REPLACE "." "/" _uri_path "${M_URI}")

    set(_dependencies "")
    foreach(_dep_uri IN LISTS M_DEPENDS)
        string(REPLACE "." "_" _dep_tgt "megaqml_${_dep_uri}")
        if(NOT TARGET ${_dep_tgt})
            message(FATAL_ERROR
                "add_mega_qml_module(${M_URI}): DEPENDS entry '${_dep_uri}' is "
                "not a declared MEGA QML module. Modules must be declared in "
                "dependency order, and import cycles must not be declared "
                "(see the function comment).")
        endif()
        list(APPEND _dependencies TARGET ${_dep_tgt})
    endforeach()
    if(_dependencies)
        set(_dependencies DEPENDENCIES ${_dependencies})
    endif()

    # All modules are declared in this single scope, so each needs a distinct
    # build location ending in its URI path; otherwise qt_add_qml_module errors
    # on a shared output directory. (This is unrelated to the deprecated use of
    # OUTPUT_DIRECTORY for dependency/import-path resolution.)
    qt_add_qml_module(${_tgt}
        URI ${M_URI}
        STATIC
        OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml_modules/${_uri_path}
        QML_FILES ${_qml_files}
        ${_dependencies}
    )

    # Compile QML to bytecode only, without ahead-of-time C++ binding generation.
    # The legacy qml.rcc shipped interpreted QML; AOT-compiled bindings are
    # stricter and permanently fail on transient undefined access (e.g. reading
    # a property off a default-valued object property before it is constructed),
    # which would silently break layouts. Bytecode keeps the original behaviour.
    set_target_properties(${_tgt} PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")

    # Linking the static plugin also links its backing target (${_tgt}).
    target_link_libraries(${ExecutableTarget} PRIVATE ${_tgt}plugin)
endfunction()

# Modules are declared in dependency order (DEPENDS entries first) so the
# QTP0005 TARGET form can be used. The DEPENDS lists mirror the `import`
# statements of each module's QML files, except for three back-edges that
# close import cycles and are deliberately omitted (declaring them is a
# generate-time error, see the function comment):
#   components.toolTips -> components.texts
#   onboard             -> onboard.syncs_types
#   onboard.syncs_types -> onboard.syncs_types.backups

# common + shared components
add_mega_qml_module(URI common                      DIR common)
add_mega_qml_module(URI components.images           DIR components/images)
add_mega_qml_module(URI components.toolTips         DIR components/toolTips
    DEPENDS common components.images)
add_mega_qml_module(URI components.texts            DIR components/texts
    DEPENDS common components.images components.toolTips)
add_mega_qml_module(URI components.accountData      DIR components/accountData
    DEPENDS common components.images components.texts)
add_mega_qml_module(URI components.busyIndicator    DIR components/busyIndicator
    DEPENDS common components.images)
add_mega_qml_module(URI components.buttons          DIR components/buttons
    DEPENDS common components.busyIndicator components.images components.texts)
add_mega_qml_module(URI components.checkBoxes       DIR components/checkBoxes
    DEPENDS common components.images components.texts)
add_mega_qml_module(URI components.chips            DIR components/chips
    DEPENDS common components.images components.texts)
add_mega_qml_module(URI components.comboBoxes       DIR components/comboBoxes
    DEPENDS common components.buttons components.images components.texts)
add_mega_qml_module(URI components.menus            DIR components/menus
    DEPENDS common components.images components.texts)
add_mega_qml_module(URI components.pages            DIR components/pages
    DEPENDS common components.buttons components.texts)
add_mega_qml_module(URI components.progressBars     DIR components/progressBars
    DEPENDS common)
add_mega_qml_module(URI components.scrollBars       DIR components/scrollBars
    DEPENDS common components.images)
add_mega_qml_module(URI components.steps            DIR components/steps
    DEPENDS common components.buttons components.images components.texts)
add_mega_qml_module(URI components.switch           DIR components/switch
    DEPENDS common components.images)
add_mega_qml_module(URI components.textFields       DIR components/textFields
    DEPENDS common components.buttons components.images components.texts
            components.toolTips)
add_mega_qml_module(URI components.views            DIR components/views
    DEPENDS common components.scrollBars components.texts)

# feature modules
add_mega_qml_module(URI backups                     DIR backups
    DEPENDS common components.busyIndicator components.buttons
            components.checkBoxes components.images components.pages
            components.steps components.textFields components.texts
            components.toolTips components.views)
add_mega_qml_module(URI syncs                       DIR syncs
    DEPENDS common components.accountData components.buttons components.pages
            components.steps components.textFields components.texts
            components.views)
add_mega_qml_module(URI onboard                     DIR onboard
    DEPENDS common components.buttons components.checkBoxes components.images
            components.pages components.textFields components.texts
            components.views)
add_mega_qml_module(URI onboard.syncs_types         DIR onboard/syncs_types
    DEPENDS backups common components.accountData components.buttons
            components.images components.pages components.steps
            components.textFields components.texts components.views onboard
            syncs)
add_mega_qml_module(URI onboard.syncs_types.backups DIR onboard/syncs_types/backups
    DEPENDS backups common components.accountData components.pages
            components.views onboard onboard.syncs_types)
add_mega_qml_module(URI change_password             DIR change_password
    DEPENDS common components.buttons components.images components.pages
            components.textFields components.texts components.views onboard)
add_mega_qml_module(URI guest                       DIR guest
    DEPENDS common components.buttons components.images components.menus
            components.progressBars components.texts onboard)
add_mega_qml_module(URI messageDialogs              DIR messageDialogs
    DEPENDS common components.buttons components.checkBoxes components.images
            components.texts)
add_mega_qml_module(URI offer                       DIR offer
    DEPENDS common components.buttons components.images)
add_mega_qml_module(URI screenshots                 DIR screenshots
    DEPENDS common components.buttons components.texts)
add_mega_qml_module(URI quick_widget                DIR quick_widget
    DEPENDS common components.buttons components.images components.texts)
add_mega_qml_module(URI settings                    DIR settings
    DEPENDS common components.buttons components.images components.menus
            components.switch components.texts components.toolTips)
add_mega_qml_module(URI sync_exclusions             DIR sync_exclusions
    DEPENDS common components.buttons components.checkBoxes
            components.comboBoxes components.images components.textFields
            components.texts)
add_mega_qml_module(URI upsell                      DIR upsell
    DEPENDS common components.buttons components.chips components.images
            components.texts)

# The per-theme colour palettes are plain QtObject data files loaded dynamically
# by common/ColorTheme.qml through a Loader using the absolute path
# qrc:/common/themes/<theme>/Colors.qml. They are not QML module types, so they
# are embedded as ordinary resources at that stable prefix instead of being part
# of the `common` module.
qt_add_resources(${ExecutableTarget} mega_qml_themes
    PREFIX "/common/themes"
    BASE "${CMAKE_CURRENT_LIST_DIR}/common/themes"
    FILES
        "${CMAKE_CURRENT_LIST_DIR}/common/themes/light/Colors.qml"
        "${CMAKE_CURRENT_LIST_DIR}/common/themes/dark/Colors.qml"
)

# Only a static Qt needs its QML plugins imported explicitly. Our own static
# module plugins already bring their registration through the *plugin_init
# object libraries linked above. With a shared Qt the scan has nothing to link,
# and on distro Qt packages it warns about every missing Qt plugin target.
if(NOT QT6_IS_SHARED_LIBS_BUILD)
    qt_import_qml_plugins(${ExecutableTarget})
endif()
