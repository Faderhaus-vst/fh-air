cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbAir VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

pb_add_plugin(PbAir
    NAME        "FH Air"
    CODE        Airx
    PRO
    CATEGORIES  Fx EQ
    SOURCES     Source/AirDsp.cpp Source/Plugin.cpp
    DSP_SOURCES Source/AirDsp.cpp
    TEST        Tests/AirTest.cpp
    STRINGS     Source/Strings.cpp)

# Test-Build: Protokoll der Host-Aufrufe (Dokumente\Faderhaus\FH Air (test) Log.txt)
if(PB_TEST_BUILD)
    target_compile_definitions(PbAir PRIVATE AIR_LOG=1)
endif()

# Eigene Schrift des Looks (Syne, OFL: Resources/fonts/OFL.txt)
juce_add_binary_data(PbAirFonts HEADER_NAME AirFonts.h NAMESPACE AirFonts SOURCES Resources/fonts/Syne.ttf)
set_target_properties(PbAirFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_link_libraries(PbAir PRIVATE PbAirFonts)

# Host-Test: lädt das gebaute VST3 wie eine DAW (Werte setzen, Editor auf/zu, Zustand speichern und in neuer Instanz laden)
#   PbAirHostTest.exe "build/PbAir_artefacts/Release/VST3/FH Air.vst3"
if(WIN32)
    juce_add_console_app(PbAirHostTest PRODUCT_NAME "PbAirHostTest")
    target_sources(PbAirHostTest PRIVATE Tests/AirHostTest.cpp)
    target_compile_definitions(PbAirHostTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(PbAirHostTest PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
    add_dependencies(PbAirHostTest PbAir_VST3)

    # Vergleichs-Host (nur zum Messen gegen andere Plugins, kein Test)
    juce_add_console_app(PbAirCompare PRODUCT_NAME "PbAirCompare")
    target_sources(PbAirCompare PRIVATE Tests/CompareHost.cpp)
    target_compile_definitions(PbAirCompare PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(PbAirCompare PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()

# Editor-Test im Prozess (wie EditorSnapshot gegen den Plugin-Code gelinkt)
add_executable(PbAirEditorTest Tests/AirEditorTest.cpp)
target_link_libraries(PbAirEditorTest PRIVATE PbAir)
target_compile_definitions(PbAirEditorTest PRIVATE $<TARGET_PROPERTY:PbAir,COMPILE_DEFINITIONS>)
target_include_directories(PbAirEditorTest PRIVATE $<TARGET_PROPERTY:PbAir,INCLUDE_DIRECTORIES>)
target_compile_features(PbAirEditorTest PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(PbAirEditorTest PRIVATE /utf-8)
endif()

design_system_add_test()
