cmake_minimum_required(VERSION 3.22)
project(DripSounds LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

set(DRIP_ENGINE_SOURCES
    src/drip/SoundRegistry.cpp
    src/drip/DripScanner.cpp
    src/drip/DripEngine.cpp
)

if(ANDROID)
    if(NOT TARGET preloader)
        FetchContent_Declare(
            preloader
            GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
            GIT_TAG main
        )
        FetchContent_MakeAvailable(preloader)
    endif()

    set(DRIP_CORE_SOURCES
        src/main.cpp
        src/core/Config.cpp
        src/core/FmodAudio.cpp
        src/core/GameBridge.cpp
        src/core/Runtime.cpp
        src/core/Signatures.cpp
    )

    add_library(DripSounds SHARED
        ${DRIP_CORE_SOURCES}
        ${DRIP_ENGINE_SOURCES}
    )

    set_target_properties(DripSounds PROPERTIES
        OUTPUT_NAME "DripSounds"
    )

    target_include_directories(DripSounds PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )

    find_library(ANDROID_LOG_LIB log REQUIRED)
    find_library(ANDROID_SYS_LIB android REQUIRED)

    target_link_libraries(DripSounds PRIVATE
        preloader
        nlohmann_json::nlohmann_json
        fmt::fmt
        ${ANDROID_LOG_LIB}
        ${ANDROID_SYS_LIB}
        dl
    )

    target_compile_options(DripSounds PRIVATE
        -Wall
        -Wextra
        -Wno-missing-field-initializers
        -ffunction-sections
        -fdata-sections
        -fvisibility=hidden
        -fvisibility-inlines-hidden
        -fno-rtti
    )

    target_link_options(DripSounds PRIVATE
        -Wl,--gc-sections
        -Wl,--hash-style=gnu
        -Wl,-z,max-page-size=16384
    )

    if(CMAKE_BUILD_TYPE STREQUAL "Release" AND CMAKE_STRIP)
        add_custom_command(TARGET DripSounds POST_BUILD
            COMMAND "${CMAKE_STRIP}" --strip-unneeded "$<TARGET_FILE:DripSounds>"
            COMMENT "Stripping libDripSounds.so"
            VERBATIM
        )
    endif()

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_custom_command(TARGET DripSounds POST_BUILD
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_levipack.py"
            --library "$<TARGET_FILE:DripSounds>"
            --assets-dir "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            --version-header "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Version.hpp"
            --output "${CMAKE_CURRENT_BINARY_DIR}/DripSounds.levipack"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/DripSounds.levipack"
        COMMENT "Packaging DripSounds.levipack"
        VERBATIM
    )
else()
    enable_testing()

    if(DRIP_NLOHMANN_JSON_INCLUDE_DIR)
        add_library(drip_nlohmann_json INTERFACE)
        target_include_directories(drip_nlohmann_json INTERFACE "${DRIP_NLOHMANN_JSON_INCLUDE_DIR}")
        add_library(nlohmann_json::nlohmann_json ALIAS drip_nlohmann_json)
    elseif(NOT TARGET nlohmann_json::nlohmann_json)
        FetchContent_Declare(
            nlohmann_json
            GIT_REPOSITORY https://github.com/nlohmann/json.git
            GIT_TAG v3.11.3
        )
        FetchContent_MakeAvailable(nlohmann_json)
    endif()

    add_executable(drip_engine_tests
        ${DRIP_ENGINE_SOURCES}
        tests/test_drip_engine.cpp
    )
    target_include_directories(drip_engine_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(drip_engine_tests PRIVATE nlohmann_json::nlohmann_json)
    target_compile_options(drip_engine_tests PRIVATE -Wall -Wextra)

    add_test(
        NAME drip_engine_tests
        COMMAND drip_engine_tests
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
endif()
