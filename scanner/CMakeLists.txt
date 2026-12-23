juce_add_console_app(moodfield-scanner PRODUCT_NAME "moodfield-scanner" COMPANY_NAME "Moodfield")
target_sources(moodfield-scanner PRIVATE main.cpp)
target_compile_definitions(moodfield-scanner PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0)
target_link_libraries(moodfield-scanner PRIVATE
    juce::juce_audio_processors_headless
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The app looks for the scanner next to itself.
add_custom_command(TARGET moodfield-scanner POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:moodfield-scanner>" "$<TARGET_FILE_DIR:moodfield>")
