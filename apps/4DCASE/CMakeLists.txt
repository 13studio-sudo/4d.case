cmake_minimum_required(VERSION 3.16)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" C4D_VERSION)
string(STRIP "${C4D_VERSION}" C4D_VERSION)
project(4DCASE VERSION ${C4D_VERSION} LANGUAGES C CXX)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/core/JsonCheck.h\">")   # a failed check of nlohmann/json throws instead of ending the program

if(WIN32 AND CMAKE_CXX_COMPILER_ID MATCHES "GNU")
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fnon-call-exceptions>)   # a wrong memory access in our own code can be caught like one in the kernel (src/core/Crash.cpp)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------- OpenCASCADE
# Either pass -DOCCT_ROOT=<install dir> (layout: inc/, <...>/lib, <...>/bin)
# or let find_package(OpenCASCADE) locate an SDK (MSYS2, vcpkg, distro).
set(OCCT_ROOT "" CACHE PATH "OpenCASCADE install root")
set(C4D_OCCT_LIBS TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo
    TKPrim TKBO TKBool TKShHealing TKFillet TKOffset TKFeat TKMesh TKHLR
    TKXSBase TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP TKIGES TKSTL
    TKCDF TKLCAF TKCAF TKVCAF TKXCAF)
if(OCCT_ROOT)
  file(GLOB_RECURSE _occt_lib_hint "${OCCT_ROOT}/*libTKernel.dll.a" "${OCCT_ROOT}/*TKernel.lib" "${OCCT_ROOT}/*libTKernel.so")
  list(GET _occt_lib_hint 0 _occt_first)
  get_filename_component(OCCT_LIBDIR "${_occt_first}" DIRECTORY)
  if(EXISTS "${OCCT_ROOT}/inc")
    set(OCCT_INCDIR "${OCCT_ROOT}/inc")
  else()
    set(OCCT_INCDIR "${OCCT_ROOT}/include/opencascade")
  endif()
  message(STATUS "OCCT include: ${OCCT_INCDIR}  lib: ${OCCT_LIBDIR}")
else()
  find_package(OpenCASCADE REQUIRED)
  set(OCCT_INCDIR ${OpenCASCADE_INCLUDE_DIR})
  set(OCCT_LIBDIR ${OpenCASCADE_LIBRARY_DIR})
endif()

# OCCT 7.8+ merged the data-exchange toolkits (TKDESTEP, TKDEIGES, TKDESTL)
file(GLOB _occt_de "${OCCT_LIBDIR}/*TKDESTEP*")
if(_occt_de)
  list(REMOVE_ITEM C4D_OCCT_LIBS TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP TKIGES TKSTL)
  list(APPEND C4D_OCCT_LIBS TKDE TKDESTEP TKDEIGES TKDESTL)
  message(STATUS "OCCT >= 7.8 data-exchange toolkits detected")
endif()

# ---------------------------------------------------------------- third party
set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
add_library(c4d_thirdparty STATIC
  ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp
  ${TP}/imgui/imgui_widgets.cpp ${TP}/imgui/imgui_demo.cpp ${TP}/imgui/imgui_stacklayout.cpp
  ${TP}/imgui/backends/imgui_impl_win32.cpp ${TP}/imgui/backends/imgui_impl_opengl3.cpp
  ${TP}/imguizmo/ImGuizmo.cpp
  ${TP}/glad/src/glad.c)
target_include_directories(c4d_thirdparty PUBLIC ${TP}/imgui ${TP}/imgui/backends ${TP}/imguizmo ${TP}/glad/include ${TP}/stb ${TP})
target_compile_definitions(c4d_thirdparty PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(c4d_thirdparty PRIVATE -O2 -w)
endif()

# ---------------------------------------------------------------- application
file(GLOB_RECURSE C4D_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
list(FILTER C4D_SRC EXCLUDE REGEX ".*/src/testrec/.*")   # separate program (4DCASE_testrec)
if(WIN32)
  list(APPEND C4D_SRC ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc)
endif()
# one function of the Open CASCADE library is compiled wrongly in the MSYS2 package: third_party/occt_fix/README.md
set(FIX ${TP}/occt_fix)
set_source_files_properties(${FIX}/BRepClass3d_SClassifier.cxx ${FIX}/BRepClass3d_BndBoxTree.cxx PROPERTIES COMPILE_OPTIONS "-w;-fno-devirtualize;-fno-ipa-icf;-fno-ipa-cp")
add_executable(4DCASE WIN32 ${C4D_SRC} ${FIX}/OcctFix.cpp ${FIX}/BRepClass3d_SClassifier.cxx ${FIX}/BRepClass3d_BndBoxTree.cxx)
target_include_directories(4DCASE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${FIX} ${OCCT_INCDIR})
target_link_directories(4DCASE PRIVATE ${OCCT_LIBDIR})
target_compile_definitions(4DCASE PRIVATE C4D_VERSION="${C4D_VERSION}" NOMINMAX _USE_MATH_DEFINES)
target_link_libraries(4DCASE PRIVATE c4d_thirdparty ${C4D_OCCT_LIBS})
if(WIN32)
  target_link_libraries(4DCASE PRIVATE opengl32 gdi32 user32 shell32 comdlg32 ole32 dwmapi ws2_32 dbghelp imm32 uuid shlwapi)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(4DCASE PRIVATE -Wall -Wno-unused-parameter -Wno-sign-compare -Wno-unused-variable -Wno-unused-function -Wno-deprecated-declarations -Wno-class-memaccess -Wno-missing-field-initializers -Wno-misleading-indentation)
endif()
set_target_properties(4DCASE PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# portable launcher "4D CASE.exe": lives next to bin\ in the portable zip and starts bin\4DCASE.exe (a shortcut that
# keeps working when the folder moves to another PC)
if(WIN32)
  add_executable(4DCASE_launcher WIN32 ${CMAKE_CURRENT_SOURCE_DIR}/src/launcher/launcher.c ${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc)
  set_target_properties(4DCASE_launcher PROPERTIES OUTPUT_NAME "4D CASE" RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/launcher)
  target_link_options(4DCASE_launcher PRIVATE -municode -static)
  # independent full-screen test recorder (AGENT > test start / MCP test_start): records even if 4D CASE closes
  add_executable(4DCASE_testrec ${CMAKE_CURRENT_SOURCE_DIR}/src/testrec/testrec.cpp)
  target_include_directories(4DCASE_testrec PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${TP}/stb ${TP})
  target_link_libraries(4DCASE_testrec PRIVATE mfplat mfreadwrite mfuuid ole32 gdi32 user32)
  target_link_options(4DCASE_testrec PRIVATE -static)
  set_target_properties(4DCASE_testrec PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()
