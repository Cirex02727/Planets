cmake_minimum_required(VERSION 3.20)

project(Planets VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Genera compile_commands.json per VS Code / clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Imposta Release come build di default se non specificata
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

# Cartelle di output: bin/{Debug/Release}/{SystemName}
set(OUTPUT_DIR "${CMAKE_SOURCE_DIR}/bin/${CMAKE_BUILD_TYPE}/${CMAKE_SYSTEM_NAME}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")

# CMake >= 4.0 ha rimosso la compatibilita' con cmake_minimum_required < 3.5 (usato da glad v0.1.36 e altre dipendenze)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
set(GH "https://github.com")

# 1. GLFW
FetchContent_Declare(
    glfw
    GIT_REPOSITORY "${GH}/glfw/glfw.git"
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# 2. GLM
FetchContent_Declare(
    glm
    GIT_REPOSITORY "${GH}/g-truc/glm.git"
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(glm)

# 3. GLAD (OpenGL 4.6 Core, retrocompatibile con 4.4 e 4.5)
FetchContent_Declare(
    glad
    GIT_REPOSITORY "${GH}/Dav1dde/glad.git"
    GIT_TAG v0.1.36
    GIT_SHALLOW TRUE
)
set(GLAD_PROFILE "core" CACHE STRING "" FORCE)
set(GLAD_API "gl=4.6" CACHE STRING "" FORCE)
set(GLAD_GENERATOR "c" CACHE STRING "" FORCE)
FetchContent_MakeAvailable(glad)

# 4. Dear ImGui (ramo docking)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY "${GH}/ocornut/imgui.git"
    GIT_TAG docking
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC glfw)

# 5. spdlog (Logging)
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY "${GH}/gabime/spdlog.git"
    GIT_TAG v1.15.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(spdlog)

# 6. FastNoiseLite (Opzionale - Header-only per rumori avanzati)
FetchContent_Declare(
    fastnoiselite
    GIT_REPOSITORY "${GH}/Auburn/FastNoiseLite.git"
    GIT_TAG master
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(fastnoiselite)

# 7. Tabelle ufficiali Transvoxel di Eric Lengyel (Pubblico Dominio)
FetchContent_Declare(
    transvoxel_tables
    GIT_REPOSITORY "${GH}/EricLengyel/Transvoxel.git"
    GIT_TAG main
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(transvoxel_tables)

# OpenGL
find_package(OpenGL REQUIRED)

# Raccoglie ricorsivamente tutti i .cpp e .h in src/
file(GLOB_RECURSE PLANETS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/*.h"
    "${CMAKE_SOURCE_DIR}/src/*.hpp"
)

# Eseguibile principale
add_executable(Planets ${PLANETS_SOURCES})

# Include directories
target_include_directories(Planets PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${transvoxel_tables_SOURCE_DIR}"
    "${fastnoiselite_SOURCE_DIR}/Cpp"
)

# Precompiled Header
target_precompile_headers(Planets PRIVATE "${CMAKE_SOURCE_DIR}/src/plpch.h")

# Linking librerie
target_link_libraries(Planets PRIVATE
    glfw
    glad
    glm::glm
    imgui
    spdlog::spdlog
    OpenGL::GL
    ${CMAKE_DL_LIBS}
)

# Ottimizzazioni / Flag compilatore
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(Planets PRIVATE -Wall -Wextra -Wpedantic)
endif()
