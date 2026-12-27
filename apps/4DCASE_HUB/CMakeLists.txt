# 4D CASE HUB - the dashboard of the 4D CASE suite (apps, OpenFOAM / 4D CASE CFD runs, case library, MCP).
#   cmake -S . -B build -G Ninja && cmake --build build
cmake_minimum_required(VERSION 3.20)
file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION" HUB_VER)   # the version comes from the VERSION file
string(STRIP "${HUB_VER}" HUB_VER)
project(4DCASE_HUB VERSION ${HUB_VER} LANGUAGES C CXX RC)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/JsonCheck.h\">")   # a failed check of nlohmann/json throws instead of ending the program
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(TP ${CMAKE_SOURCE_DIR}/third_party)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 MONITOR_VERSION="${PROJECT_VERSION}")
if(MINGW)
  add_compile_options(-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/= -Wall -Wno-unused-parameter -Wno-missing-field-initializers)
  add_link_options(-static -static-libgcc -static-libstdc++)
endif()
add_library(mon_imgui STATIC
  ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp ${TP}/imgui/imgui_widgets.cpp
  ${TP}/imgui/backends/imgui_impl_win32.cpp ${TP}/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(mon_imgui PUBLIC ${TP}/imgui ${TP}/imgui/backends)
target_compile_options(mon_imgui PRIVATE -w)
target_compile_definitions(mon_imgui PRIVATE C4D_DOCK_KEEP_RATIO)
add_executable(hub WIN32
  src/main.cpp src/MonitorApp.cpp src/MonitorPanels.cpp src/Collector.cpp src/Library.cpp src/Stop.cpp src/Tools.cpp src/MonitorTools.cpp src/MonitorDock.cpp src/MonitorSettings.cpp src/shared_ui/C4dUi.cpp src/shared_ui/C4dZip.cpp src/shared_ui/C4dSuite.cpp src/shared_ui/C4dFolder.cpp src/MonitorSuite.cpp src/app/Theme.cpp src/Mcp.cpp src/MonitorMcp.cpp src/stb_impl.cpp
  src/app/Icons.cpp src/app/Util.cpp src/gl/glload.cpp
  resources/monitor.rc)
target_include_directories(hub PRIVATE src src/shared_ui src/app ${TP} ${TP}/stb)
target_link_libraries(hub PRIVATE mon_imgui opengl32 gdi32 dwmapi imm32 shell32 ole32 uuid psapi ws2_32 comdlg32 iphlpapi)
target_link_options(hub PRIVATE -municode)
set_target_properties(hub PROPERTIES OUTPUT_NAME "4D CASE HUB")
