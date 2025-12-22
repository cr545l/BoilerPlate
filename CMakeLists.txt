cmake_minimum_required(VERSION 3.20)
project(Engine VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# VS 솔루션 폴더 사용
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/bin)

include(FetchContent)

# GLFW
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

# SDL2
FetchContent_Declare(
    SDL2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-2.30.10
)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)

# ImGui (docking branch)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.5-docking
)

# glad
FetchContent_Declare(
    glad
    GIT_REPOSITORY https://github.com/Dav1dde/glad.git
    GIT_TAG v2.0.8
    SOURCE_SUBDIR cmake
)

FetchContent_MakeAvailable(glfw SDL2 imgui glad)

glad_add_library(glad_gl_core_46 REPRODUCIBLE API gl:core=4.6)

# ImGui library
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui_lib PUBLIC glfw glad_gl_core_46)

# Main executable (single exe, dual mode)
add_executable(${PROJECT_NAME}
    src/main.cpp
    src/shared_memory.c
    src/shared_memory.h
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    glfw
    SDL2::SDL2-static
    imgui_lib
    glad_gl_core_46
)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE opengl32)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

# ============================================================
# VS 솔루션 폴더 구조 설정
# ============================================================

# 서드파티 라이브러리들
set_target_properties(glfw PROPERTIES FOLDER "ThirdParty/GLFW")
if(TARGET update_mappings)
    set_target_properties(update_mappings PROPERTIES FOLDER "ThirdParty/GLFW")
endif()
if(TARGET uninstall)
    set_target_properties(uninstall PROPERTIES FOLDER "ThirdParty/GLFW")
endif()

set_target_properties(SDL2-static PROPERTIES FOLDER "ThirdParty/SDL2")
if(TARGET sdl_headers_copy)
    set_target_properties(sdl_headers_copy PROPERTIES FOLDER "ThirdParty/SDL2")
endif()
if(TARGET SDL2_test)
    set_target_properties(SDL2_test PROPERTIES FOLDER "ThirdParty/SDL2")
endif()

set_target_properties(imgui_lib PROPERTIES FOLDER "ThirdParty/ImGui")
set_target_properties(glad_gl_core_46 PROPERTIES FOLDER "ThirdParty/glad")

# 메인 프로젝트
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER "Engine")
