juce_add_gui_app(moodfield
    PRODUCT_NAME "Moodfield"
    COMPANY_NAME "Moodfield"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/icon/moodfield.png"
    NEEDS_WEBVIEW2 TRUE)

file(GLOB MOODFIELD_UI_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/ui/dist/*")
if(NOT MOODFIELD_UI_FILES)
    message(FATAL_ERROR "The screen is not built. Run scripts/build.ps1 first.")
endif()
juce_add_binary_data(moodfield-ui NAMESPACE UiData HEADER_NAME UiData.h SOURCES ${MOODFIELD_UI_FILES})

target_sources(moodfield PRIVATE
    src/AppFolders.cpp
    src/AudioEngine.cpp
    src/ControlSurface.cpp
    src/CrashRecord.cpp
    src/Main.cpp
    src/MainView.cpp
    src/MidiMonitor.cpp
    src/PluginLibrary.cpp
    src/PluginRack.cpp
    src/ProcessCost.cpp
    src/SessionStore.cpp
    src/SoundBanks.cpp
    src/SpaceLinks.cpp
    src/Take.cpp
    src/Track.cpp
    src/TrackWorkers.cpp)

target_compile_definitions(moodfield PRIVATE
    JUCE_ASIO=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_DIRECTSOUND=0
    JUCE_WASAPI=1
    JUCE_WEB_BROWSER=1
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:moodfield,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="${MOODFIELD_VERSION}")

target_link_libraries(moodfield PRIVATE
    moodfield-core
    moodfield-ui
    avrt
    dbghelp
    psapi
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
