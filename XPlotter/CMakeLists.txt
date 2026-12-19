# ============================================================================
#  XPlotter : compilation Windows / Linux / macOS avec CMake.
#
#  (Sous Windows, le projet Visual Studio XPlotter.vcxproj reste utilisable ;
#   ce fichier sert surtout a Linux, macOS et a la compilation automatique
#   GitHub Actions : .github/workflows/xplotter.yml)
#
#    cmake -S XPlotter -B build -DCMAKE_BUILD_TYPE=Release
#    cmake --build build --config Release
#
#  Resultat : build/XPlotter/<win_x64|lin_x64|mac_x64>/XPlotter.xpl
#  Sous macOS, le binaire est universel (Apple Silicon + Intel).
# ============================================================================

cmake_minimum_required(VERSION 3.16)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures macOS")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "macOS minimum (std::filesystem)")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # /MT

project(XPlotter CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(SDK  ${ROOT}/third_party/XPSDK)

add_library(XPlotter MODULE
	main.cpp
	Recorder.cpp
	DatarefCatalog.cpp
	PlotWindow.cpp
	${ROOT}/Common/ui/ImGuiXPWindow.cpp
	${ROOT}/third_party/imgui/imgui.cpp
	${ROOT}/third_party/imgui/imgui_draw.cpp
	${ROOT}/third_party/imgui/imgui_tables.cpp
	${ROOT}/third_party/imgui/imgui_widgets.cpp
	${ROOT}/third_party/implot/implot.cpp
	${ROOT}/third_party/implot/implot_items.cpp
)

target_include_directories(XPlotter PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}
	${ROOT}/Common
	${ROOT}/third_party/imgui
	${ROOT}/third_party/implot
	${SDK}/CHeaders/XPLM
)

target_compile_definitions(XPlotter PRIVATE
	XPLM200 XPLM210 XPLM300 XPLM301 XPLM302 XPLM303 XPLM400
	XPGUI_WITH_IMPLOT
	$<$<NOT:$<CONFIG:Debug>>:NDEBUG>
)

if (WIN32)
	set(PLAT win_x64)
	target_compile_definitions(XPlotter PRIVATE IBM=1 APL=0 LIN=0 WIN32 _WINDOWS _CRT_SECURE_NO_WARNINGS NOMINMAX)
	target_link_libraries(XPlotter PRIVATE ${SDK}/Libraries/Win/XPLM_64.lib opengl32)
elseif (APPLE)
	set(PLAT mac_x64)   # nom du dossier impose par X-Plane, meme pour un binaire universel
	target_compile_definitions(XPlotter PRIVATE IBM=0 APL=1 LIN=0 GL_SILENCE_DEPRECATION)
	target_compile_options(XPlotter PRIVATE -F${SDK}/Libraries/Mac)
	target_link_options(XPlotter PRIVATE
		-F${SDK}/Libraries/Mac
		-exported_symbols_list ${CMAKE_CURRENT_SOURCE_DIR}/xplotter.sym_mac)
	target_link_libraries(XPlotter PRIVATE "-framework XPLM" "-framework OpenGL")
	# Signature ad hoc : obligatoire pour qu'un plugin se charge sur Apple Silicon
	add_custom_command(TARGET XPlotter POST_BUILD
		COMMAND /usr/bin/codesign -s - -f $<TARGET_FILE:XPlotter>)
else ()
	set(PLAT lin_x64)
	target_compile_definitions(XPlotter PRIVATE IBM=0 APL=0 LIN=1)
	target_compile_options(XPlotter PRIVATE -fPIC)
	# Les fonctions XPLM et OpenGL sont fournies par X-Plane au chargement.
	# libstdc++ embarque : le plugin ne depend pas de la version installee.
	target_link_options(XPlotter PRIVATE
		-static-libstdc++ -static-libgcc
		$<$<NOT:$<CONFIG:Debug>>:-s>
		-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/xplotter.sym)
endif ()

set_target_properties(XPlotter PROPERTIES
	PREFIX ""
	SUFFIX ".xpl"
	OUTPUT_NAME "XPlotter"
	LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/XPlotter/${PLAT}
)
# Generateurs multi-configuration (Visual Studio, Xcode) : pas de sous-dossier Release/Debug
foreach (cfg Debug Release RelWithDebInfo MinSizeRel)
	string(TOUPPER ${cfg} CFG)
	set_target_properties(XPlotter PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${CFG} ${CMAKE_BINARY_DIR}/XPlotter/${PLAT})
endforeach ()
