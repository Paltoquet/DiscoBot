cmake_minimum_required(VERSION 3.16)
project(DiscoBot LANGUAGES CXX)

# DPP's coroutine support needs C++20 (it's propagated by the dpp target anyway).
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- DPP, built from source as a static library ----
set(BUILD_SHARED_LIBS   OFF CACHE BOOL "" FORCE)
# DPP's static voice linking expects Unix ".a" archives, so it breaks with MSVC.
set(BUILD_VOICE_SUPPORT OFF CACHE BOOL "" FORCE)
set(DPP_BUILD_TEST      OFF CACHE BOOL "" FORCE)
set(DPP_INSTALL         OFF CACHE BOOL "" FORCE)
set(DPP_NO_VCPKG        ON  CACHE BOOL "" FORCE)
set(DPP_NO_CONAN        ON  CACHE BOOL "" FORCE)

add_subdirectory(ThirdParty/DPP)

# Without DPP_STATIC the headers mark everything __declspec(dllimport/dllexport).
# PUBLIC so it applies both when building dpp and when compiling against it.
target_compile_definitions(dpp PUBLIC DPP_STATIC)

# ---- Src files
file(GLOB DISCORD_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Discord/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Discord/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/LLM/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/LLM/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Commands/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Commands/*.hpp")

add_executable(DiscoBot src/main.cpp ${DISCORD_SOURCES})
target_include_directories(DiscoBot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(DiscoBot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/json)
target_link_libraries(DiscoBot PRIVATE dpp)

# ---- llamacpp
# I prefer to build the static lib separatly, let user decide which backend they want to use and build config.
# cmake -B build-static -DGGML_VULKAN=ON -DLLAMA_BUILD_TESTS=OFF -DBUILD_SHARED_LIBS=OFF
# cmake --build build-static --config Release --target llama
# then move the include and static lib to Thirdparty, dont forget $<CONFIG>
set(LLAMACPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/llamacpp")

target_include_directories(DiscoBot PRIVATE
    "${LLAMACPP_DIR}/include"
    "${LLAMACPP_DIR}/ggml/include")

target_link_libraries(DiscoBot PRIVATE
    "${LLAMACPP_DIR}/lib/$<CONFIG>/llama.lib"
    "${LLAMACPP_DIR}/lib/$<CONFIG>/ggml.lib"
    "${LLAMACPP_DIR}/lib/$<CONFIG>/ggml-cpu.lib"
    "${LLAMACPP_DIR}/lib/$<CONFIG>/ggml-base.lib"
    # VULKAN's deps
    "${LLAMACPP_DIR}/lib/$<CONFIG>/ggml-vulkan.lib"
    "${LLAMACPP_DIR}/lib/$<CONFIG>/shaderc_combined.lib")

# The static Vulkan backend needs vulkan-1.lib from the Vulkan SDK
find_package(Vulkan REQUIRED)
target_link_libraries(DiscoBot PRIVATE Vulkan::Vulkan)

# ---- Macros
set(DISCORD_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data" CACHE PATH "Default data directory")
target_compile_definitions(DiscoBot PRIVATE
    SERVER_DATA_DIR="${DISCORD_DATA_DIR}"
)

# Keep the src/ folder layout in the Visual Studio Solution Explorer.
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" FILES src/main.cpp ${DISCORD_SOURCES})

if(MSVC)
    target_compile_options(DiscoBot PRIVATE /utf-8)
    # Make DiscoBot the startup project when opening the generated .sln.
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT DiscoBot)
endif()

# DPP links statically, but its bundled OpenSSL / zlib are DLL import libraries,
# so their DLLs must be next to the exe.
if(WIN32 AND NOT MINGW)
    set(DPP_WIN32_BIN "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/DPP/win32/bin")
    add_custom_command(TARGET DiscoBot POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${DPP_WIN32_BIN}/libcrypto-3-x64.dll"
            "${DPP_WIN32_BIN}/libssl-3-x64.dll"
            "${DPP_WIN32_BIN}/legacy.dll"
            "${DPP_WIN32_BIN}/zlib1.dll"
            "${DPP_WIN32_BIN}/opus.dll"
            "$<TARGET_FILE_DIR:DiscoBot>"
        COMMENT "Copying DPP runtime DLLs next to DiscoBot.exe")
endif()
