cmake_minimum_required(VERSION 3.22)

# Xcode 27 supports macOS 12 and later. Universal binary: Apple Silicon + Intel.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

project(Lindra VERSION 1.8.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(JUCE)

set(LINDRA_DSP_SOURCES
    Source/dsp/SpectralEngine.cpp
    Source/dsp/MultiResolutionEngine.cpp
    Source/dsp/SensitivityCurve.cpp)

# Checking for, downloading and installing new versions (the UPDATE button)
set(LINDRA_UPDATE_SOURCES
    Source/update/UpdateCore.cpp
    Source/update/UpdateService.cpp)

set(LINDRA_PLUGIN_SOURCES
    ${LINDRA_DSP_SOURCES}
    ${LINDRA_UPDATE_SOURCES}
    Source/Parameters.cpp
    Source/Presets.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/gui/LookAndFeel.cpp
    Source/gui/Controls.cpp
    Source/gui/SpectrumView.cpp)

# The version number is only written in project() above; everything else takes it from here.
set(LINDRA_DEFINITIONS
    "LINDRA_VERSION_STRING=\"${PROJECT_VERSION}\""
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

# The Swedish manual is embedded so the plug-in can open it on any computer.
juce_add_binary_data(LindraBinaryData SOURCES Docs/Lindra-manual.html)

#==============================================================================
# The plug-in: AU (Logic, GarageBand), VST3 (Reaper, Cubase, Ableton, Studio One...)
# and a standalone app.
juce_add_plugin(Lindra
    VERSION ${PROJECT_VERSION}
    # Hosts list the plug-in under this maker. The bundle id and the manufacturer code are from when the maker
    # was called Lindra Audio. Hosts find the plug-in in saved sessions by the codes, so they stay as they are.
    COMPANY_NAME "Kompass"
    BUNDLE_ID "se.lindraaudio.lindra"
    PLUGIN_MANUFACTURER_CODE Lnda
    PLUGIN_CODE Lndr
    FORMATS AU VST3 AAX Standalone
    PRODUCT_NAME "Lindra"
    DESCRIPTION "Dynamic resonance suppressor"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Fx EQ Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect
    AAX_CATEGORY AAX_ePlugInCategory_Dynamics
    AAX_COPY_DIR "${CMAKE_SOURCE_DIR}/Release/AAX (unsigned)"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Lindra processes the audio input in standalone mode.")

target_sources(Lindra PRIVATE ${LINDRA_PLUGIN_SOURCES})
target_include_directories(Lindra PRIVATE Source)
target_compile_definitions(Lindra PUBLIC ${LINDRA_DEFINITIONS})
target_link_libraries(Lindra
    PRIVATE juce::juce_audio_utils juce::juce_dsp LindraBinaryData
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

#==============================================================================
# Test runners (Apple Silicon only, not installed)
juce_add_console_app(LindraDspTests PRODUCT_NAME "LindraDspTests")
target_sources(LindraDspTests PRIVATE Tests/DspTests.cpp ${LINDRA_DSP_SOURCES})
target_include_directories(LindraDspTests PRIVATE Source)
target_compile_definitions(LindraDspTests PRIVATE ${LINDRA_DEFINITIONS})
target_link_libraries(LindraDspTests
    PRIVATE juce::juce_dsp juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(LindraDspTests PROPERTIES OSX_ARCHITECTURES arm64)

juce_add_console_app(LindraPluginTests PRODUCT_NAME "LindraPluginTests")
target_sources(LindraPluginTests PRIVATE Tests/PluginTests.cpp ${LINDRA_PLUGIN_SOURCES})
target_include_directories(LindraPluginTests PRIVATE Source)
target_compile_definitions(LindraPluginTests PRIVATE ${LINDRA_DEFINITIONS} JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(LindraPluginTests
    PRIVATE juce::juce_audio_utils juce::juce_dsp LindraBinaryData
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(LindraPluginTests PROPERTIES OSX_ARCHITECTURES arm64)

# Signatures, version checks and a whole update from a local "release page" into temporary folders.
juce_add_console_app(LindraUpdateTests PRODUCT_NAME "LindraUpdateTests")
target_sources(LindraUpdateTests PRIVATE Tests/UpdateTests.cpp ${LINDRA_UPDATE_SOURCES})
target_include_directories(LindraUpdateTests PRIVATE Source)
target_compile_definitions(LindraUpdateTests PRIVATE ${LINDRA_DEFINITIONS})
target_link_libraries(LindraUpdateTests
    PRIVATE juce::juce_data_structures
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(LindraUpdateTests PROPERTIES OSX_ARCHITECTURES arm64)

# Loads the built AU and VST3 exactly like a DAW does (run after building the plug-in).
juce_add_console_app(LindraHostTests PRODUCT_NAME "LindraHostTests" PLUGINHOST_AU TRUE)
target_sources(LindraHostTests PRIVATE Tests/HostTests.cpp)
target_compile_definitions(LindraHostTests PRIVATE ${LINDRA_DEFINITIONS} JUCE_PLUGINHOST_VST3=1)
target_link_libraries(LindraHostTests
    PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(LindraHostTests PROPERTIES OSX_ARCHITECTURES arm64)
