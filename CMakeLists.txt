# (touched so Visual Studio re-scans the source list: ExtCmd.cpp, ExtCmd_Debug.cpp are new)
cmake_minimum_required(VERSION 3.25)
project(quaked3 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(GLEW REQUIRED)
find_package(glm CONFIG REQUIRED)

file(GLOB SOURCES CONFIGURE_DEPENDS "*.cpp" "*.h")
# stale files that are not part of the current program
# (the three old files are deleted from the repo, but stay excluded in case a copy is still lying around)
list(FILTER SOURCES EXCLUDE REGEX "/(CmdTransform|build|win_proj|WndView)\\.cpp$")
add_executable(quaked3 WIN32 ${SOURCES} win_qe3.rc)
set_target_properties(quaked3 PROPERTIES OUTPUT_NAME SlipgateEd)

# Dear ImGui (docking branch, v1.93.1-docking), vendored in imgui/ with its Win32 + OpenGL3 backends.
# listed here because the glob above only looks at this folder
file(GLOB IMGUI_SOURCES CONFIGURE_DEPENDS "imgui/*.cpp" "imgui/*.h")
target_sources(quaked3 PRIVATE ${IMGUI_SOURCES})
target_include_directories(quaked3 PRIVATE "${CMAKE_SOURCE_DIR}/imgui")
source_group("imgui" FILES ${IMGUI_SOURCES})

target_compile_definitions(quaked3 PRIVATE GLM_ENABLE_EXPERIMENTAL GLM_FORCE_CTOR_INIT _CRT_SECURE_NO_WARNINGS)
target_link_libraries(quaked3 PRIVATE GLEW::GLEW glm::glm opengl32 glu32 comctl32 dwmapi uxtheme)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT quaked3)

# the fgds/ folder of the source tree goes next to the exe on every build
if(EXISTS "${CMAKE_SOURCE_DIR}/fgds")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/fgds" "$<TARGET_FILE_DIR:quaked3>/fgds"
		COMMENT "Copying fgds/ next to the exe")
endif()

# the startup map and its wad (put startup.map and SGE_startup.wad in the source root) go next to the exe
foreach(f startup.map SGE_startup.wad)
	if(EXISTS "${CMAKE_SOURCE_DIR}/${f}")
		add_custom_command(TARGET quaked3 POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/${f}" "$<TARGET_FILE_DIR:quaked3>/${f}"
			COMMENT "Copying ${f} next to the exe")
	endif()
endforeach()

# settings survive a "Delete Cache and Reconfigure": keep a copy of your cfg in the source root as
# sge_default.cfg and it is put next to the exe (as sge_debug.cfg for Debug, sge.cfg otherwise) after
# each build, but only if that file is not there yet, so a live cfg is never overwritten
if(EXISTS "${CMAKE_SOURCE_DIR}/sge_default.cfg")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}/sge_default.cfg" "-DDST=$<TARGET_FILE_DIR:quaked3>/$<IF:$<CONFIG:Debug>,sge_debug.cfg,sge.cfg>" -P "${CMAKE_SOURCE_DIR}/copy_if_missing.cmake"
		COMMENT "Putting the default settings file next to the exe if there is none")
endif()

# the old-style defs/ folder (if the source root has one) goes next to the exe too
if(EXISTS "${CMAKE_SOURCE_DIR}/defs")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/defs" "$<TARGET_FILE_DIR:quaked3>/defs"
		COMMENT "Copying defs/ next to the exe")
endif()
