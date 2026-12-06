cmake_minimum_required(VERSION 3.25)
project(quaked3 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(GLEW REQUIRED)
find_package(glm CONFIG REQUIRED)

file(GLOB SOURCES CONFIGURE_DEPENDS "*.cpp" "*.h")
# stale files that are not part of the current program
list(FILTER SOURCES EXCLUDE REGEX "/(CmdTransform|build|win_proj|WndView)\\.cpp$")
add_executable(quaked3 WIN32 ${SOURCES} win_qe3.rc)
set_target_properties(quaked3 PROPERTIES OUTPUT_NAME eQuakEd)

target_compile_definitions(quaked3 PRIVATE GLM_ENABLE_EXPERIMENTAL GLM_FORCE_CTOR_INIT _CRT_SECURE_NO_WARNINGS)
target_link_libraries(quaked3 PRIVATE GLEW::GLEW glm::glm opengl32 glu32 comctl32 dwmapi uxtheme)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT quaked3)
