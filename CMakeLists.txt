cmake_minimum_required(VERSION 3.22)
project(moodfield VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# The number that a player sees: 0.0n.000 for a step, and 0.0n.00n for the work inside it.
set(MOODFIELD_VERSION "0.02.000")

option(MOODFIELD_BUILD_APP "Build the Windows application" ${WIN32})

enable_testing()
add_subdirectory(core)

if(MOODFIELD_BUILD_APP)
    set(JUCE_WEBVIEW2_PACKAGE_LOCATION "${CMAKE_SOURCE_DIR}/.tools/nuget" CACHE PATH "WebView2 SDK folder")
    add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)
    add_subdirectory(app)
    add_subdirectory(scanner)
    add_subdirectory(tools/pad-scout EXCLUDE_FROM_ALL)
    add_subdirectory(tools/param-list EXCLUDE_FROM_ALL)
endif()
