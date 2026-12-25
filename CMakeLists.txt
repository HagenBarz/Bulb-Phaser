cmake_minimum_required(VERSION 3.22)

# macOS defaults (Universal Binary arm64 + x86_64, macOS 11.0+)
if(APPLE)
    if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment version")
    endif()
    if(NOT DEFINED CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL "")
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS build architectures")
    endif()
endif()

set(BULBPHASER_VERSION "1.0.0" CACHE STRING "Plugin version (major.minor.patch)")
project(BulbPhaser VERSION ${BULBPHASER_VERSION} LANGUAGES C CXX)

if(UNIX AND CMAKE_BINARY_DIR MATCHES "'")
    message(FATAL_ERROR
        "CMAKE_BINARY_DIR contains a single quote ('): ${CMAKE_BINARY_DIR}\n"
        "JUCE's vst3_helper post-build command uses shell redirection that breaks on single quotes in the build path.\n"
        "Please pass an out-of-tree build directory without quotes (e.g. -B /tmp/bulb-phaser-build) "
        "or rename the checkout directory (e.g. Bulb-Phaser).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# ---------------------------------------------------------------------------
# Optimisations – aggressive like the Makefile, but CI-friendly
# (GCC/Clang only; MSVC uses its defaults plus JUCE's recommended flags)
# ---------------------------------------------------------------------------
option(BULBPHASER_AGGRESSIVE_OPT "Use -O3 + LTO + sse4.1 like the Projucer Makefile" ON)

if(BULBPHASER_AGGRESSIVE_OPT AND NOT MSVC)
    set(CMAKE_C_FLAGS_RELEASE          "-O3 -DNDEBUG" CACHE STRING "" FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE        "-O3 -DNDEBUG" CACHE STRING "" FORCE)
    set(CMAKE_C_FLAGS_RELWITHDEBINFO   "-O3 -g -DNDEBUG" CACHE STRING "" FORCE)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O3 -g -DNDEBUG" CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# Static MSVC runtime so Windows VST3/Standalone need no external VC++ redistributable
# ---------------------------------------------------------------------------
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# JUCE
# ---------------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout")
set(JUCE_GIT_TAG "9.0.7" CACHE STRING "JUCE git tag")
option(BULBPHASER_COPY_PLUGIN_AFTER_BUILD "Copy plugins after build" OFF)

if(NOT JUCE_DIR AND DEFINED ENV{JUCE_DIR} AND EXISTS "$ENV{JUCE_DIR}/CMakeLists.txt")
    set(JUCE_DIR "$ENV{JUCE_DIR}")
endif()

if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(STATUS "Using local JUCE at ${JUCE_DIR}")
    add_subdirectory("${JUCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    message(STATUS "Fetching JUCE ${JUCE_GIT_TAG}")
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${JUCE_GIT_TAG}
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# Formats
# ---------------------------------------------------------------------------
if(APPLE)
    set(BULBPHASER_DEFAULT_FORMATS AU VST3 LV2 Standalone)
else()
    set(BULBPHASER_DEFAULT_FORMATS VST3 LV2 Standalone)
endif()

set(BULBPHASER_FORMATS "${BULBPHASER_DEFAULT_FORMATS}" CACHE STRING "Plugin formats")

set(_extra_plugin_args "")
# Only copy on real user machines, not in CI
if(UNIX AND NOT APPLE AND DEFINED ENV{HOME} AND NOT DEFINED ENV{CI})
    list(APPEND _extra_plugin_args VST3_COPY_DIR "$ENV{HOME}/.vst3/Haba the Jut")
endif()

juce_add_plugin(BulbPhaser
    VERSION                     "${PROJECT_VERSION}"
    COMPANY_NAME                "Haba the Jut"
    COMPANY_WEBSITE             "https://hagenbarz.de"
    COMPANY_EMAIL               "mail@hagenbarz.de"
    COMPANY_COPYRIGHT           "Copyright (C) Haba the Jut"
    BUNDLE_ID                   "com.HabatheJut.BulbPhaser"
    PLUGIN_MANUFACTURER_CODE    HbTJ
    PLUGIN_CODE                 UnVi
    PRODUCT_NAME                "Bulb Phaser"
    PLUGIN_NAME                 "Bulb Phaser"
    DESCRIPTION                 "Bulb Phaser"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${BULBPHASER_COPY_PLUGIN_AFTER_BUILD}
    FORMATS                     ${BULBPHASER_FORMATS}
    VST3_CATEGORIES             Fx Modulation
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AU_EXPORT_PREFIX            BulbPhaserAU
    LV2URI                      "https://hagenbarz.de/plugins/BulbPhaser"
    LV2_PLUGIN_CLASS            ModulatorPlugin
    NEEDS_WEB_BROWSER           FALSE
    NEEDS_CURL                  FALSE
    ${_extra_plugin_args}
)

target_sources(BulbPhaser
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

if(BULBPHASER_AGGRESSIVE_OPT AND NOT MSVC)
    target_compile_options(BulbPhaser
        PRIVATE
            -fno-math-errno
            -fno-trapping-math
    )
    # SSE4.1 only on x86 (not for the macOS Universal Binary)
    if(NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        target_compile_options(BulbPhaser PRIVATE -msse4.1)
    endif()
endif()

target_compile_definitions(BulbPhaser
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        $<$<BOOL:${WIN32}>:NOMINMAX>
)

target_link_libraries(BulbPhaser
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        $<$<BOOL:${BULBPHASER_AGGRESSIVE_OPT}>:juce::juce_recommended_lto_flags>
        juce::juce_recommended_warning_flags
)

if(BULBPHASER_AGGRESSIVE_OPT)
    target_link_options(BulbPhaser
        PUBLIC
            $<$<AND:$<CXX_COMPILER_ID:GNU>,$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>>:-flto=auto>
    )
endif()
