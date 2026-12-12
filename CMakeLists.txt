# (touched so Visual Studio re-scans the source list: ImGuiHost.cpp and the imgui/ folder are new)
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
set_target_properties(quaked3 PROPERTIES OUTPUT_NAME eQuakEd)

# Dear ImGui (docking branch, v1.93.1-docking), vendored in imgui/ with its Win32 + OpenGL3 backends.
# listed here because the glob above only looks at this folder
file(GLOB IMGUI_SOURCES CONFIGURE_DEPENDS "imgui/*.cpp" "imgui/*.h")
target_sources(quaked3 PRIVATE ${IMGUI_SOURCES})
target_include_directories(quaked3 PRIVATE "${CMAKE_SOURCE_DIR}/imgui")
source_group("imgui" FILES ${IMGUI_SOURCES})

target_compile_definitions(quaked3 PRIVATE GLM_ENABLE_EXPERIMENTAL GLM_FORCE_CTOR_INIT _CRT_SECURE_NO_WARNINGS)
target_link_libraries(quaked3 PRIVATE GLEW::GLEW glm::glm opengl32 glu32 comctl32 dwmapi uxtheme)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT quaked3)

# Quarry (Tools > Quarry) is hosted by the WebView2 control. The SDK comes from NuGet at configure
# time (or put an unpacked Microsoft.Web.WebView2 package in a webview2/ folder here). Without it the
# build still works and the menu item explains why Quarry is unavailable
set(WV2_VERSION 1.0.2739.15)
set(WV2_DIR "${CMAKE_BINARY_DIR}/webview2")
if(EXISTS "${CMAKE_SOURCE_DIR}/webview2/build/native/include/WebView2.h")
	set(WV2_DIR "${CMAKE_SOURCE_DIR}/webview2")
elseif(NOT EXISTS "${WV2_DIR}/build/native/include/WebView2.h")
	file(DOWNLOAD "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${WV2_VERSION}/microsoft.web.webview2.${WV2_VERSION}.nupkg"
		"${CMAKE_BINARY_DIR}/webview2.nupkg" STATUS WV2_STATUS TLS_VERIFY ON)
	list(GET WV2_STATUS 0 WV2_CODE)
	if(WV2_CODE EQUAL 0)
		file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/webview2.nupkg" DESTINATION "${WV2_DIR}")
	else()
		message(WARNING "Could not download the WebView2 SDK (${WV2_STATUS}). Quarry will be unavailable in this build.")
	endif()
endif()
if(EXISTS "${WV2_DIR}/build/native/include/WebView2.h")
	if(CMAKE_GENERATOR_PLATFORM MATCHES "ARM64")
		set(WV2_ARCH arm64)
	elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
		set(WV2_ARCH x64)
	else()
		set(WV2_ARCH x86)
	endif()
	target_include_directories(quaked3 PRIVATE "${WV2_DIR}/build/native/include")
	target_compile_definitions(quaked3 PRIVATE EQ_HAS_WEBVIEW2)
	target_link_libraries(quaked3 PRIVATE "${WV2_DIR}/build/native/${WV2_ARCH}/WebView2Loader.dll.lib")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WV2_DIR}/build/native/${WV2_ARCH}/WebView2Loader.dll" "$<TARGET_FILE_DIR:quaked3>"
		COMMENT "Copying WebView2Loader.dll next to the exe")
endif()

# the quarry/ folder (Quarry.html and its fonts) goes next to the exe on every build
if(EXISTS "${CMAKE_SOURCE_DIR}/quarry")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/quarry" "$<TARGET_FILE_DIR:quaked3>/quarry"
		COMMENT "Copying quarry/ next to the exe")
endif()

# the fgds/ folder of the source tree goes next to the exe on every build
if(EXISTS "${CMAKE_SOURCE_DIR}/fgds")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/fgds" "$<TARGET_FILE_DIR:quaked3>/fgds"
		COMMENT "Copying fgds/ next to the exe")
endif()

# settings survive a "Delete Cache and Reconfigure": keep a copy of your cfg in the source root as
# eqd_default.cfg and it is put next to the exe (as eqd_debug.cfg for Debug, eqd.cfg otherwise) after
# each build, but only if that file is not there yet, so a live cfg is never overwritten
if(EXISTS "${CMAKE_SOURCE_DIR}/eqd_default.cfg")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}/eqd_default.cfg" "-DDST=$<TARGET_FILE_DIR:quaked3>/$<IF:$<CONFIG:Debug>,eqd_debug.cfg,eqd.cfg>" -P "${CMAKE_SOURCE_DIR}/copy_if_missing.cmake"
		COMMENT "Putting the default settings file next to the exe if there is none")
endif()

# the old-style defs/ folder (if the source root has one) goes next to the exe too
if(EXISTS "${CMAKE_SOURCE_DIR}/defs")
	add_custom_command(TARGET quaked3 POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/defs" "$<TARGET_FILE_DIR:quaked3>/defs"
		COMMENT "Copying defs/ next to the exe")
endif()
