# A silent tool that prints the parameters of installed plugins. It is not part of the app.
juce_add_console_app(param-list PRODUCT_NAME "param-list" COMPANY_NAME "Moodfield")
target_sources(param-list PRIVATE main.cpp)
target_compile_definitions(param-list PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(param-list PRIVATE
    juce::juce_audio_processors_headless
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
