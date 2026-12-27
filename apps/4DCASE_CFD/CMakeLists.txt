cmake_minimum_required(VERSION 3.20)
# the version comes from the VERSION file (one place)
file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION" CFD_VER)
string(STRIP "${CFD_VER}" CFD_VER)
project(4DCASE_CFD VERSION ${CFD_VER} LANGUAGES C CXX)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/JsonCheck.h\">")   # a failed check of nlohmann/json throws instead of ending the program

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
                        CFD_VERSION="${PROJECT_VERSION}")
if(MINGW)
  add_compile_options(-Wall -Wno-unused-parameter -Wno-missing-field-initializers)
# no build-machine paths in the binaries (__FILE__ in asserts / logs)
add_compile_options(-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=)
  # one portable folder: no libstdc++/libgcc DLLs to ship
  add_link_options(-static -static-libgcc -static-libstdc++)
endif()

set(TP ${CMAKE_SOURCE_DIR}/third_party)

# ---- core (no UI): geometry, case model, OpenFOAM I/O, engine, results
add_library(cfdcore STATIC
  src/app/Util.cpp
  src/ui3d/C4dFolder.cpp
  src/geom/TriMesh.cpp
  src/case/CaseModel.cpp
  src/case/FoamDict.cpp
  src/case/CaseIO.cpp
  src/engine/Process.cpp
  src/engine/Engine.cpp
  src/engine/Pipeline.cpp
  src/post/Results.cpp
  src/third_party_impl.cpp)
target_include_directories(cfdcore PUBLIC ${TP} ${TP}/stb src)
target_link_libraries(cfdcore PUBLIC shell32 ole32 uuid)

# ---- the app
if(EXISTS ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(imgui STATIC
  ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp ${TP}/imgui/imgui_widgets.cpp
  ${TP}/imgui/backends/imgui_impl_win32.cpp ${TP}/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${TP}/imgui ${TP}/imgui/backends)
target_compile_options(imgui PRIVATE -w)

add_executable(4DCASE_CFD WIN32
  src/main.cpp
  src/gl/glload.cpp
  src/render/Renderer.cpp
  src/render/Camera.cpp
  src/app/App.cpp
  src/app/AppChrome.cpp
  src/app/AppPanels.cpp
  src/ui3d/C4dUi.cpp src/ui3d/C4dZip.cpp src/ui3d/C4dSuite.cpp src/app/AppSuite.cpp
  src/app/AppViewport.cpp
  src/app/AppMesh.cpp
  src/app/AppPlane.cpp
  src/app/AppDiag.cpp
  src/app/AppParallel.cpp src/app/AppStream.cpp src/app/AppPreflight.cpp src/app/AppMcp.cpp src/app/Api.cpp
  src/app/Theme.cpp
  src/app/Settings.cpp
  src/app/Icons.cpp
  resources/app.rc)
target_link_libraries(4DCASE_CFD PRIVATE cfdcore imgui opengl32 gdi32 dwmapi comdlg32 imm32 shlwapi psapi ws2_32)
target_link_options(4DCASE_CFD PRIVATE -municode)
endif()

# ---- tests (headless)
add_executable(cfd_selftest tests/selftest.cpp)
target_link_libraries(cfd_selftest PRIVATE cfdcore)

# ---- launcher at the package root ("4D CASE CFD.exe" -> bin\4DCASE_CFD.exe)
add_executable(launcher WIN32 src/launcher.cpp resources/app.rc)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "4D CASE CFD")
target_link_options(launcher PRIVATE -municode)
