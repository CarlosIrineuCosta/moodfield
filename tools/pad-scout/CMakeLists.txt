# A silent tool that measures synth presets. It is not part of the app.
juce_add_console_app(pad-scout PRODUCT_NAME "pad-scout" COMPANY_NAME "Moodfield")
target_sources(pad-scout PRIVATE main.cpp)
target_compile_definitions(pad-scout PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(pad-scout PRIVATE
    juce::juce_audio_processors_headless
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
