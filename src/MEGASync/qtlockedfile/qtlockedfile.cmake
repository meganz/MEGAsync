
set(DESKTOP_APP_LOCKED_FILE_HEADERS
    qtlockedfile/qtlockedfile.h
)

set(DESKTOP_APP_LOCKED_FILE_SOURCES
    qtlockedfile/qtlockedfile.cpp
)

target_sources_conditional(${ExecutableTarget}
   FLAG UNIX
   QT_AWARE
   PRIVATE
   qtlockedfile/qtlockedfile_unix.cpp
)

target_sources_conditional(${ExecutableTarget}
   FLAG WIN32
   QT_AWARE
   PRIVATE
   qtlockedfile/qtlockedfile_win.cpp
)

target_sources(${ExecutableTarget}
    PRIVATE
    ${DESKTOP_APP_LOCKED_FILE_HEADERS}
    ${DESKTOP_APP_LOCKED_FILE_SOURCES}
)

set (INCLUDE_DIRECTORIES
    ${CMAKE_CURRENT_LIST_DIR}
)

target_include_directories(${ExecutableTarget} PRIVATE ${INCLUDE_DIRECTORIES})
