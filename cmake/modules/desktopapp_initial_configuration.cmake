#
# Initial CMake configuration for the MEGA Desktop app project
#

include(detect_host_architecture)

if(CMAKE_HOST_APPLE)

    # Setup CMAKE_OSX_DEPLOYMENT_TARGET before project()
    # The same minimum for Intel and arm64: the one of the Qt version we ship (Qt 6.8 supports
    # macOS 12 and later). Qt advises against a lower deployment target, the app would likely
    # crash at runtime on those systems.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum OS X deployment version")

    # A plain CACHE set does not replace a value already stored in CMakeCache.txt (build
    # folders configured before the bump keep 10.15/11.1), nor one passed with -D. Fail
    # early instead of producing an app that installs but cannot start on macOS 12.
    if(CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "12.0")
        message(FATAL_ERROR "CMAKE_OSX_DEPLOYMENT_TARGET ${CMAKE_OSX_DEPLOYMENT_TARGET} is below the minimum of the Qt version we ship (12.0). Reconfigure from a clean cache.")
    endif()

    message(STATUS "Minimum OS X deployment version is set to ${CMAKE_OSX_DEPLOYMENT_TARGET}")

endif()

if (WIN32)
    set(CMAKE_GENERATOR_TOOLSET "v143")
endif()
