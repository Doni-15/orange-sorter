cmake_minimum_required(VERSION 3.20)
project(OrangeSorterSimulator VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# System graphics & math packages (Arch Linux: glfw, glew, glm, mesa/libglvnd)
find_package(OpenGL REQUIRED)
find_package(GLEW REQUIRED)
find_package(glfw3 REQUIRED)
find_package(glm REQUIRED)

include(FetchContent)

# Fetch Dear ImGui v1.91.8
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

# Fetch nlohmann/json v3.11.3
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

# Download single-header stb_image_write.h for direct PNG screenshot export
set(STB_DIR "${CMAKE_BINARY_DIR}/_deps/stb")
file(MAKE_DIRECTORY "${STB_DIR}")
if(NOT EXISTS "${STB_DIR}/stb_image_write.h")
    file(DOWNLOAD
        "https://raw.githubusercontent.com/nothings/stb/master/stb_image_write.h"
        "${STB_DIR}/stb_image_write.h"
        TLS_VERIFY ON
    )
endif()

# Dear ImGui static library (GLFW + OpenGL3 backend)
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL GLEW::GLEW)

# Core library (Config, Math, Mesh, Kinematics, Physics, Simulation, Inspection) shared by app + unit tests
add_library(orange_sorter_logic STATIC
    src/core/Config.cpp
    src/core/Logger.cpp
    src/rendering/Mesh.cpp
    src/mechanical/Kinematics.cpp
    src/physics/PhysicsWorld.cpp
    src/simulation/SensorSimulator.cpp
    src/simulation/SortingController.cpp
    src/inspection/InspectionTools.cpp
)
target_include_directories(orange_sorter_logic PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(orange_sorter_logic PUBLIC
    glm::glm
    nlohmann_json::nlohmann_json
    GLEW::GLEW
    OpenGL::GL
)
target_compile_options(orange_sorter_logic PRIVATE -Wall -Wextra -Wno-unused-parameter)

# Main Interactive 3D OpenGL Application
add_executable(orange_sorter_sim
    src/main.cpp
    src/application/Application.cpp
    src/rendering/Shader.cpp
    src/rendering/Renderer.cpp
    src/camera/CameraController.cpp
    src/scene/SceneGraph.cpp
    src/mechanical/ModelBuilder.cpp
    src/ui/DebugUI.cpp
)
target_include_directories(orange_sorter_sim PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${STB_DIR}
)
target_link_libraries(orange_sorter_sim PRIVATE
    orange_sorter_logic
    imgui_lib
    glfw
    GLEW::GLEW
    OpenGL::GL
    glm::glm
)
target_compile_options(orange_sorter_sim PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_compile_definitions(orange_sorter_sim PRIVATE
    SIM_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
)

# Automated Geometry, Kinematics & Physics QA Test Suite
enable_testing()
add_executable(test_geometry_physics
    tests/test_geometry_physics.cpp
)
target_include_directories(test_geometry_physics PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(test_geometry_physics PRIVATE
    orange_sorter_logic
)
target_compile_definitions(test_geometry_physics PRIVATE
    SIM_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
)
add_test(NAME GeometryKinematicsPhysicsQA COMMAND test_geometry_physics)
