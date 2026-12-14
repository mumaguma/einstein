cmake_minimum_required(VERSION 3.21)

# Static CRT on MSVC so the game does not need the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(einstein VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    SDL2
    URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.30.11.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL2)

set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDL2TTF_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2TTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDL2TTF_INSTALL OFF CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)

FetchContent_Declare(
    SDL2_ttf
    URL https://github.com/libsdl-org/SDL_ttf/archive/refs/tags/release-2.24.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_GetProperties(SDL2_ttf)
if(NOT sdl2_ttf_POPULATED)
    FetchContent_Populate(SDL2_ttf)
endif()

# SDL_ttf's release archive does not include the freetype submodule.
if(NOT EXISTS "${sdl2_ttf_SOURCE_DIR}/external/freetype/CMakeLists.txt")
    FetchContent_Declare(
        freetype_src
        URL https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_GetProperties(freetype_src)
    if(NOT freetype_src_POPULATED)
        FetchContent_Populate(freetype_src)
    endif()
    file(REMOVE_RECURSE "${sdl2_ttf_SOURCE_DIR}/external/freetype")
    file(COPY "${freetype_src_SOURCE_DIR}/" DESTINATION "${sdl2_ttf_SOURCE_DIR}/external/freetype")
endif()

add_subdirectory("${sdl2_ttf_SOURCE_DIR}" "${sdl2_ttf_BINARY_DIR}" EXCLUDE_FROM_ALL)

set(EINSTEIN_FONT "${CMAKE_SOURCE_DIR}/third_party/SourceSans3-Regular.otf")
set(EINSTEIN_ICON "${CMAKE_SOURCE_DIR}/resources/einstein.ico")
set(EINSTEIN_ICON_PNG "${CMAKE_SOURCE_DIR}/resources/einstein-icon.png")
set(EINSTEIN_SFX_CLICK "${CMAKE_SOURCE_DIR}/resources/sfx/click.wav")
set(EINSTEIN_SFX_PLACE "${CMAKE_SOURCE_DIR}/resources/sfx/place.wav")
set(EINSTEIN_SFX_EXCLUDE "${CMAKE_SOURCE_DIR}/resources/sfx/exclude.wav")
set(EINSTEIN_SFX_WIN "${CMAKE_SOURCE_DIR}/resources/sfx/win.wav")
set(EINSTEIN_SFX_LOSE "${CMAKE_SOURCE_DIR}/resources/sfx/lose.wav")
set(EINSTEIN_SPLASH "${CMAKE_SOURCE_DIR}/resources/splash.png")
string(REPLACE "\\" "/" EINSTEIN_FONT_RC "${EINSTEIN_FONT}")
string(REPLACE "\\" "/" EINSTEIN_ICON_RC "${EINSTEIN_ICON}")
string(REPLACE "\\" "/" EINSTEIN_ICON_PNG_RC "${EINSTEIN_ICON_PNG}")
string(REPLACE "\\" "/" EINSTEIN_SFX_CLICK_RC "${EINSTEIN_SFX_CLICK}")
string(REPLACE "\\" "/" EINSTEIN_SFX_PLACE_RC "${EINSTEIN_SFX_PLACE}")
string(REPLACE "\\" "/" EINSTEIN_SFX_EXCLUDE_RC "${EINSTEIN_SFX_EXCLUDE}")
string(REPLACE "\\" "/" EINSTEIN_SFX_WIN_RC "${EINSTEIN_SFX_WIN}")
string(REPLACE "\\" "/" EINSTEIN_SFX_LOSE_RC "${EINSTEIN_SFX_LOSE}")
string(REPLACE "\\" "/" EINSTEIN_SPLASH_RC "${EINSTEIN_SPLASH}")
configure_file("${CMAKE_SOURCE_DIR}/resources/einstein.rc.in"
               "${CMAKE_BINARY_DIR}/einstein.rc" @ONLY)

add_executable(logic-test
    src/logic/rng.cpp
    src/logic/engine.cpp
    src/logic/test_main.cpp)
target_include_directories(logic-test PRIVATE src/logic)
if(MSVC)
    target_compile_options(logic-test PRIVATE /W3 /EHsc)
endif()

add_executable(einstein WIN32
    src/logic/rng.cpp
    src/logic/engine.cpp
    src/ui/glyphs.cpp
    src/ui/platform.cpp
    src/ui/app.cpp
    src/ui/main.cpp
    "${CMAKE_BINARY_DIR}/einstein.rc"
    resources/dpi.manifest)
set_target_properties(einstein PROPERTIES OUTPUT_NAME Einstein)
target_include_directories(einstein PRIVATE src/logic src/ui "${CMAKE_SOURCE_DIR}/third_party")
target_link_libraries(einstein PRIVATE SDL2::SDL2-static SDL2_ttf::SDL2_ttf-static)
if(MSVC)
    target_compile_options(einstein PRIVATE /W3 /EHsc)
    target_link_options(einstein PRIVATE "/MANIFEST:EMBED")
endif()
if(MINGW)
    target_link_options(einstein PRIVATE -static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic)
endif()

# Optional Authenticode signature. Set -DEINSTEIN_SIGN_PFX=cert.pfx and
# -DEINSTEIN_SIGN_PASSWORD=secret when a trusted certificate is available.
if(EINSTEIN_SIGN_PFX)
    add_custom_command(TARGET einstein POST_BUILD
        COMMAND signtool sign /fd SHA256 /td SHA256 /tr http://timestamp.digicert.com
                /f "${EINSTEIN_SIGN_PFX}" /p "${EINSTEIN_SIGN_PASSWORD}"
                "$<TARGET_FILE:einstein>"
        COMMENT "Signing Einstein.exe"
        VERBATIM)
endif()

find_program(WIX_CANDLE NAMES candle candle.exe)
find_program(WIX_LIGHT NAMES light light.exe)
if(WIX_CANDLE AND WIX_LIGHT)
    add_custom_target(einstein-msi
        COMMAND "${WIX_CANDLE}" -arch x64
                "-dEinsteinExe=$<TARGET_FILE:einstein>"
                -o "${CMAKE_BINARY_DIR}/einstein.wixobj"
                "${CMAKE_SOURCE_DIR}/packaging/einstein.wxs"
        COMMAND "${WIX_LIGHT}" -o "${CMAKE_BINARY_DIR}/EinsteinPuzzle.msi"
                "${CMAKE_BINARY_DIR}/einstein.wixobj"
        DEPENDS einstein
        COMMENT "Building EinsteinPuzzle.msi"
        VERBATIM)
endif()
