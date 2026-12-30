cmake_minimum_required(VERSION 3.20)
file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION" CR_VER)   # the version comes from the VERSION file
string(STRIP "${CR_VER}" CR_VER)
project(4DCASE_RENDERING VERSION ${CR_VER} LANGUAGES C CXX RC)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/JsonCheck.h\">")   # a failed check of nlohmann/json throws instead of ending the program
# no build-machine paths in the binaries (__FILE__ in asserts of header-only libraries)
add_compile_options(-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/= -ffile-prefix-map=${CMAKE_SOURCE_DIR}/=)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

find_package(OpenCASCADE REQUIRED)
find_package(OpenImageDenoise REQUIRED)
find_package(glfw3 REQUIRED)
find_package(GLEW REQUIRED)
find_package(nlohmann_json REQUIRED)

set(TP ${CMAKE_SOURCE_DIR}/third_party)
set(IMGUI ${TP}/imgui)

# ---- core: scene, materials, import, scene files (no GL)
add_library(crcore STATIC
  src/scene/Scene.cpp
  src/scene/Materials.cpp
  src/scene/Studios.cpp
  src/scene/StudioSet.cpp
  src/scene/Layers.cpp
  src/io/Importer.cpp
  src/io/SceneFile.cpp
  src/ui/C4dFolder.cpp)
target_include_directories(crcore PUBLIC src ${OpenCASCADE_INCLUDE_DIR})
target_compile_definitions(crcore PUBLIC GLM_ENABLE_EXPERIMENTAL NOMINMAX WIN32_LEAN_AND_MEAN CR_VERSION="${PROJECT_VERSION}")
target_compile_options(crcore PUBLIC -Wno-deprecated-declarations -mavx2 -mfma)
target_link_libraries(crcore PUBLIC nlohmann_json::nlohmann_json shell32 ole32 uuid
  TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo TKMesh TKShHealing
  TKXSBase TKDE TKDESTEP TKDEIGES TKDEGLTF TKDEOBJ TKDESTL TKRWMesh TKXCAF TKLCAF TKCAF TKCDF TKVCAF)

# ---- UI libraries
add_library(imgui STATIC
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/imgui_demo.cpp
  ${IMGUI}/backends/imgui_impl_glfw.cpp ${IMGUI}/backends/imgui_impl_opengl3.cpp
  ${TP}/ImGuizmo/src/ImGuizmo.cpp)
target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends ${TP}/ImGuizmo/src)
target_link_libraries(imgui PUBLIC glfw opengl32)

# ---- renderer (GL compute path tracer, denoiser, video, offline jobs)
add_library(crrender STATIC
  src/render/GLUtil.cpp
  src/render/PathTracer.cpp
  src/render/Denoiser.cpp
  src/render/VideoWriter.cpp
  src/render/RenderJob.cpp
  src/render/BlenderBridge.cpp
  src/io/StickerGrab.cpp
  src/third_party_impl.cpp)
target_include_directories(crrender PUBLIC ${TP}/tinybvh ${TP}/stb)
target_link_libraries(crrender PUBLIC crcore GLEW::glew glfw opengl32 OpenImageDenoise mfplat mfreadwrite mfuuid ole32)

# ---- one function of the Open CASCADE library is compiled wrongly in the MSYS2 package: third_party/occt_fix/README.md
set(FIX ${TP}/occt_fix)
add_library(occtfix OBJECT ${FIX}/OcctFix.cpp ${FIX}/BRepClass3d_SClassifier.cxx ${FIX}/BRepClass3d_BndBoxTree.cxx)
target_include_directories(occtfix PUBLIC ${FIX} ${OpenCASCADE_INCLUDE_DIR})
target_compile_options(occtfix PRIVATE -w -fno-devirtualize -fno-ipa-icf -fno-ipa-cp)

# ---- the app
add_executable(4DCASE_RENDERING WIN32
  src/main.cpp
  src/App.cpp
  src/Api.cpp
  src/ui/Window.cpp
  src/ui/Settings.cpp
  src/ui/Grabber.cpp
  src/ui/C4dUi.cpp
  src/ui/C4dZip.cpp
  src/ui/C4dSuite.cpp
  src/ui/Suite.cpp
  src/ui/Theme.cpp
  src/ui/Chrome.cpp
  src/ui/Icons.cpp
  src/ui/Panels.cpp
  src/ui/RenderDialog.cpp
  src/ui/McpPanel.cpp
  resources/app.rc)
target_link_libraries(4DCASE_RENDERING PRIVATE occtfix crrender imgui shlwapi comdlg32 shell32 dwmapi ws2_32)
target_link_options(4DCASE_RENDERING PRIVATE -static-libgcc -static-libstdc++)

# ---- command line tools / tests
add_executable(cr_import tools/cr_import.cpp)
target_link_libraries(cr_import PRIVATE occtfix crcore)

add_executable(cr_bench tools/cr_bench.cpp)
target_link_libraries(cr_bench PRIVATE crrender)

# ---- launcher at the package root
add_executable(launcher WIN32 src/launcher/Launcher.cpp resources/app.rc)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "4D CASE RENDERING")
target_link_options(launcher PRIVATE -static -municode)
target_link_libraries(launcher PRIVATE shlwapi)

