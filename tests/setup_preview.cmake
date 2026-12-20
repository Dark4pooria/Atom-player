# The setup windows on a pretend user: a private registry and scratch folders. Included from src/setup/setup.cmake.
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/setup_preview.cpp)
  add_executable(setup_preview tests/setup_preview.cpp ${setup_sources} src/setup/setup.rc src/app/app.manifest)
  target_include_directories(setup_preview PRIVATE tests)
  target_compile_definitions(setup_preview PRIVATE ATOM_ROOT="${CMAKE_SOURCE_DIR}")
  target_link_libraries(setup_preview PRIVATE atom_setup atom_ui atom_core comctl32 dwmapi)
  add_test(NAME setup_preview COMMAND setup_preview --test)
  set_tests_properties(setup_preview PROPERTIES TIMEOUT 120)
endif()
