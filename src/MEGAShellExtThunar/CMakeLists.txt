cmake_minimum_required(VERSION 3.16.0)
project(MEGAShellExtThunar LANGUAGES C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(THUNARX REQUIRED thunarx-3)

set(SOURCES
    MEGAShellExt.c
    mega_ext_client.c
)

set(HEADERS
    MEGAShellExt.h
    mega_ext_client.h
)

# A module: the file manager loads it at run time, nothing links to it
add_library(${PROJECT_NAME} MODULE ${SOURCES} ${HEADERS})

target_include_directories(${PROJECT_NAME} PRIVATE ${THUNARX_INCLUDE_DIRS})
target_link_libraries(${PROJECT_NAME} ${THUNARX_LIBRARIES})

# Get Thunar extensions path
pkg_get_variable(EXTENSIONS_PATH thunarx-3 extensionsdir)

install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${EXTENSIONS_PATH})
