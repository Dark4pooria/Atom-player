cmake_minimum_required(VERSION 3.24)
file(STRINGS VERSION ATOM_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)   # a new number reaches build folders that are already there
project(AtomPlayer VERSION ${ATOM_VERSION} LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no runtime to install
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
string(REPLACE "." "," ATOM_VERSION_COMMAS ${ATOM_VERSION})

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN STRICT _WIN32_WINNT=0x0A00 WINVER=0x0A00
                        ATOM_VERSION="${ATOM_VERSION}")
add_compile_definitions($<$<COMPILE_LANGUAGE:RC>:ATOM_VERSION_COMMAS=${ATOM_VERSION_COMMAS}>)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/Zc:__cplusplus;/Zc:preprocessor;/MP;/EHsc;/guard:cf;/Zi;/Brepro>"
                    $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/O2> $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/Gw>
                    $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/GL>)
# /Brepro, and only the name of the .pdb: the same source gives the same bytes in every folder at any time. package.ps1 relies on it.
add_link_options(/Brepro /PDBALTPATH:%_PDB%)
# 0x800: imported DLLs come from System32 only, never from the program's own folder.
add_link_options(/guard:cf /CETCOMPAT /DEPENDENTLOADFLAG:0x800 /DEBUG $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF> $<$<CONFIG:Release>:/LTCG> /INCREMENTAL:NO)
include_directories(src)

# Libraries and programs appear once their sources exist, so parts can be built on their own.
function(atom_library name dir)
  file(GLOB srcs CONFIGURE_DEPENDS src/${dir}/*.cpp)
  if(srcs)
    add_library(${name} STATIC ${srcs})
    target_link_libraries(${name} PUBLIC ${ARGN})
  endif()
endfunction()
atom_library(atom_core core shlwapi shell32 ole32 bcrypt)
atom_library(atom_engine engine atom_core winhttp bcrypt user32)
# The player loads exactly this engine file and no other.
set(engine_dll ${CMAKE_SOURCE_DIR}/third_party/mpv/libmpv-2.dll)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${engine_dll})
if(TARGET atom_engine)
  file(SHA256 ${engine_dll} engine_sha256)
  target_include_directories(atom_engine PUBLIC third_party/mpv/include)
  target_compile_definitions(atom_engine PRIVATE ATOM_ENGINE_SHA256="${engine_sha256}")
endif()
atom_library(atom_ui ui d2d1 dwrite d3d11 dxgi dcomp dwmapi user32 gdi32 uxtheme imm32 ole32)
# The font. A static library loses its resources, so every program that draws takes the file itself.
if(TARGET atom_ui)
  set(inter_rc ${CMAKE_SOURCE_DIR}/src/ui/inter.rc)
  set_source_files_properties(${inter_rc} PROPERTIES OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/assets/fonts/Inter.ttf)
  target_sources(atom_ui INTERFACE $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${inter_rc}>)
endif()

file(GLOB app_srcs CONFIGURE_DEPENDS src/app/*.cpp)
if(EXISTS ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
  add_executable(AtomPlayer WIN32 ${app_srcs} src/app/app.rc src/app/app.manifest)
  target_link_libraries(AtomPlayer PRIVATE atom_engine atom_ui atom_core comdlg32 shell32 ole32 oleaut32 uuid comctl32 shcore propsys)
  add_custom_command(TARGET AtomPlayer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:AtomPlayer>/engine
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/third_party/mpv/libmpv-2.dll $<TARGET_FILE_DIR:AtomPlayer>/engine
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/third_party/mpv/version.txt $<TARGET_FILE_DIR:AtomPlayer>/engine)
endif()

include(src/setup/setup.cmake OPTIONAL)     # AtomPlayerSetup, Uninstall, packer

enable_testing()
include(tests/tests.cmake OPTIONAL)
