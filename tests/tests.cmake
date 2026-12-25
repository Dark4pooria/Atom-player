# Tests. Each target appears once its source exists. They are console programs with main() or wmain().
# ctest --test-dir <build folder> runs them all, silently (null audio output).
file(GLOB test_inputs CONFIGURE_DEPENDS tests/*.cpp src/app/*.cpp)   # configure again when one appears

function(atom_test name)   # atom_test(<name> SOURCES <extra files>... LIBS <libraries>...)
  cmake_parse_arguments(arg "" "" "SOURCES;LIBS" ${ARGN})
  foreach(source tests/${name}.cpp ${arg_SOURCES})
    if(NOT EXISTS ${CMAKE_SOURCE_DIR}/${source})
      return()
    endif()
  endforeach()
  foreach(library ${arg_LIBS})
    if(library MATCHES "^atom_" AND NOT TARGET ${library})
      return()
    endif()
  endforeach()
  add_executable(${name} tests/${name}.cpp ${arg_SOURCES})
  target_include_directories(${name} PRIVATE tests)
  target_compile_definitions(${name} PRIVATE ATOM_ROOT="${CMAKE_SOURCE_DIR}")
  target_link_libraries(${name} PRIVATE ${arg_LIBS})
  if("atom_engine" IN_LIST arg_LIBS)
    add_dependencies(${name} test_engine)
  endif()
  if(NOT name STREQUAL "ui_gallery")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "ATOM_AO=null" TIMEOUT 300)
  endif()
endfunction()

# The engine next to the test programs, where bundledEngine() looks for it.
set(engine_files ${CMAKE_BINARY_DIR}/engine/libmpv-2.dll ${CMAKE_BINARY_DIR}/engine/version.txt)
add_custom_command(OUTPUT ${engine_files}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/engine
  COMMAND ${CMAKE_COMMAND} -E copy_if_different third_party/mpv/libmpv-2.dll third_party/mpv/version.txt ${CMAKE_BINARY_DIR}/engine
  DEPENDS third_party/mpv/libmpv-2.dll third_party/mpv/version.txt
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_custom_target(test_engine DEPENDS ${engine_files})
if(TARGET AtomPlayer)
  add_dependencies(AtomPlayer test_engine)   # it copies the same files: never at the same time
endif()

atom_test(core_tests LIBS atom_core)
atom_test(player_tests SOURCES tests/player_without_format.cpp LIBS atom_engine atom_core)
if(TARGET player_tests)
  set_tests_properties(player_tests PROPERTIES TIMEOUT 900)   # everything twice: once for each way of drawing
endif()
atom_test(updater_tests LIBS atom_engine atom_core)
atom_test(app_tests SOURCES src/app/app.cpp src/app/app_playback.cpp src/app/app_effects.cpp src/app/app_updates.cpp src/app/path_opener.cpp
                            src/app/incoming_files.cpp src/app/commands.cpp src/app/file_dialogs.cpp tests/app_command_tests.cpp tests/app_update_tests.cpp
          LIBS atom_engine atom_ui atom_core comdlg32 shell32 ole32 oleaut32 uuid comctl32 shcore propsys)
foreach(name app_tests updater_tests)   # no clips, so only a part ran (see the head of app_tests.cpp); no Python, so nothing ran
  if(TARGET ${name})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endforeach()
atom_test(ui_gallery LIBS atom_ui atom_core)
atom_test(glass_tests LIBS atom_ui atom_core d3d11 dxgi)
atom_test(setup_tests LIBS atom_setup atom_core)
if(TARGET ui_gallery)
  add_test(NAME ui_gallery COMMAND ui_gallery --test)
endif()

# The real windows on a pretend App, for working on the look without the engine: the playlist view with the panels, and the control bars.
file(GLOB preview_sources CONFIGURE_DEPENDS src/app/*.cpp)
list(FILTER preview_sources EXCLUDE REGEX "/(app|app_playback|app_effects|app_updates|commands|main)\\.cpp$")
foreach(name app_preview bars_preview)
  if(EXISTS ${CMAKE_SOURCE_DIR}/tests/fake_app.cpp AND EXISTS ${CMAKE_SOURCE_DIR}/tests/${name}.cpp AND TARGET atom_engine)
    add_executable(${name} WIN32 tests/${name}.cpp tests/fake_app.cpp ${preview_sources} src/app/app.rc src/app/app.manifest)
    target_link_libraries(${name} PRIVATE atom_engine atom_ui atom_core comdlg32 shell32 ole32 oleaut32 uuid comctl32 shcore propsys)
    add_test(NAME ${name} COMMAND ${name} --test)
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
  endif()
endforeach()

# The real main window on the same pretend App.
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/fake_app.cpp AND EXISTS ${CMAKE_SOURCE_DIR}/src/app/main_window.cpp AND TARGET atom_engine)
  add_executable(window_preview WIN32 tests/window_preview.cpp tests/player_end.cpp tests/fake_app.cpp ${preview_sources} src/app/app.rc src/app/app.manifest)
  target_link_libraries(window_preview PRIVATE atom_engine atom_ui atom_core comdlg32 shell32 ole32 oleaut32 uuid comctl32 shcore propsys)
  add_test(NAME window_preview COMMAND window_preview --test)
endif()
