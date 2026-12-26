cmake_minimum_required(VERSION 3.25)
project(DarkLight VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(COMMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSSE-NG" CACHE PATH "alandtse's CommonLibSSE-NG")
if(NOT EXISTS "${COMMONLIB_DIR}/CMakeLists.txt")
	message(FATAL_ERROR "CommonLibSSE-NG is missing: clone https://github.com/alandtse/CommonLibSSE-NG (19.0.0, with submodules) into extern/CommonLibSSE-NG")
endif()
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_DIR}" CommonLibSSE EXCLUDE_FROM_ALL)
if(NOT COMMAND add_commonlibsse_plugin)
	include("${COMMONLIB_DIR}/cmake/CommonLibSSE.cmake")
endif()

find_package(nlohmann_json CONFIG REQUIRED)
find_path(DETOURS_INCLUDE_DIR "detours/detours.h" REQUIRED)
find_library(DETOURS_LIBRARY detours REQUIRED)

# The shader is compiled into the DLL, once for the flat games and once for VR.
set(FXC_HINTS "")
if(DEFINED ENV{WindowsSdkVerBinPath})
	file(TO_CMAKE_PATH "$ENV{WindowsSdkVerBinPath}" SDK_BIN)
	list(APPEND FXC_HINTS "${SDK_BIN}/x64")
endif()
find_program(FXC NAMES fxc HINTS ${FXC_HINTS} REQUIRED)
file(GLOB SHADER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.hlsl*")
set(SHADER_OUT "${CMAKE_CURRENT_BINARY_DIR}/gen/shaders")
set(SHADER_HEADERS "")
foreach(VARIANT "DarkLightCS" "DarkLightCS_VR" "MeterCS" "HandsCS")
	set(DEFINES "")
	string(REPLACE "_VR" "" SOURCE "${VARIANT}")
	if(VARIANT MATCHES "_VR$")
		set(DEFINES "/DVR=1")
	endif()
	add_custom_command(
		OUTPUT "${SHADER_OUT}/${VARIANT}.h"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADER_OUT}"
		COMMAND "${FXC}" /nologo /T cs_5_0 /E main /O3 /WX ${DEFINES} /Vn g_${VARIANT} /Fh "${SHADER_OUT}/${VARIANT}.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SOURCE}.hlsl"
		DEPENDS ${SHADER_SOURCES}
		COMMENT "fxc ${VARIANT}"
		VERBATIM)
	list(APPEND SHADER_HEADERS "${SHADER_OUT}/${VARIANT}.h")
endforeach()
add_custom_target(Shaders DEPENDS ${SHADER_HEADERS})

add_commonlibsse_plugin(${PROJECT_NAME} NAME "Dark Light" AUTHOR "Saint" VERSION ${PROJECT_VERSION} USE_ADDRESS_LIBRARY SOURCES
	src/main.cpp
	src/Bodies.cpp
	src/Bridge.cpp
	src/Exposure.cpp
	src/Localization.cpp
	src/Menu.cpp
	src/Probe.cpp
	src/Renderer.cpp
	src/Settings.cpp
	src/World.cpp
)
add_dependencies(${PROJECT_NAME} Shaders)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
target_compile_options(${PROJECT_NAME} PRIVATE /Zc:preprocessor /permissive- /EHsc /utf-8 /W4 /external:W0 /external:anglebrackets /Zi)
target_link_options(${PROJECT_NAME} PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
target_include_directories(${PROJECT_NAME} PRIVATE src api "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE extern/SKSEMenuFramework extern/ShaderBridge "${DETOURS_INCLUDE_DIR}")
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json "${DETOURS_LIBRARY}" d3d11)

option(DARKLIGHT_TESTS "Build the offline tests" ON)
if(DARKLIGHT_TESTS)
	enable_testing()
	add_executable(DarkLightTests tests/Tests.cpp)
	add_dependencies(DarkLightTests Shaders)
	target_compile_options(DarkLightTests PRIVATE /Zc:preprocessor /permissive- /EHsc /utf-8 /W4)
	target_compile_definitions(DarkLightTests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
	target_include_directories(DarkLightTests PRIVATE src api "${CMAKE_CURRENT_BINARY_DIR}/gen")
	target_link_libraries(DarkLightTests PRIVATE d3d11 d3dcompiler dxguid)
	add_test(NAME DarkLightTests COMMAND DarkLightTests)
endif()
