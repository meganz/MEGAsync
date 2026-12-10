cmake_minimum_required(VERSION 3.16.0)
project(MEGAShellExtNemo LANGUAGES C)

find_package(PkgConfig REQUIRED)
pkg_search_module(NEMO_EXT REQUIRED libnemo-extension)

set(SOURCES
    mega_ext_module.c
    mega_ext_client.c
    mega_notify_client.c
    MEGAShellExt.c
)

set(HEADERS
    MEGAShellExt.h
    mega_ext_client.h
    mega_notify_client.h
)

# A module: the file manager loads it at run time, nothing links to it
add_library(${PROJECT_NAME} MODULE ${SOURCES} ${HEADERS})

target_include_directories(${PROJECT_NAME} PRIVATE ${NEMO_EXT_INCLUDE_DIRS})
target_link_libraries(${PROJECT_NAME} ${NEMO_EXT_LIBRARIES})

# Get nemo extensions path
pkg_get_variable(EXTENSIONS_PATH ${NEMO_EXT_MODULE_NAME} extensiondir)

install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${EXTENSIONS_PATH})

# Install emblems
set(HICOLOR share/icons/hicolor)
foreach(SIZE 32x32 64x64)
    install(DIRECTORY data/emblems/${SIZE}/ DESTINATION ${HICOLOR}/${SIZE}/emblems)
endforeach()
