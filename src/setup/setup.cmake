# packer, AtomPlayerSetup and Uninstall. Included from the top CMakeLists.txt, so paths start at the project root.
add_library(atom_setup STATIC src/setup/payload.cpp src/setup/install_steps.cpp src/setup/files.cpp src/setup/registry.cpp
            src/setup/shortcut.cpp src/setup/locations.cpp src/setup/protection.cpp src/setup/private_copy.cpp)
target_link_libraries(atom_setup PUBLIC atom_core cabinet bcrypt advapi32 ntdll ole32 shell32 shlwapi user32 uuid)

add_executable(packer src/setup/packer.cpp)
target_link_libraries(packer PRIVATE atom_setup)

# Made by: packer <folder with AtomPlayer.exe, Uninstall.exe, engine, ...> <file>. Empty builds a setup without files, for development.
set(ATOM_PAYLOAD "" CACHE FILEPATH "Payload that AtomPlayerSetup carries")

set(setup_sources src/setup/command_line.cpp src/setup/silent.cpp src/setup/worker.cpp src/setup/setup_controls.cpp
    src/setup/setup_window.cpp src/setup/install_window.cpp src/setup/remove_window.cpp)

function(atom_setup_program name)
  add_executable(${name} WIN32 src/setup/setup_main.cpp ${setup_sources} src/setup/setup.rc src/app/app.manifest)
  target_link_libraries(${name} PRIVATE atom_setup atom_ui atom_core comctl32 dwmapi)
endfunction()

atom_setup_program(AtomPlayerSetup)
if(ATOM_PAYLOAD)
  file(REAL_PATH "${ATOM_PAYLOAD}" payload BASE_DIRECTORY ${CMAKE_SOURCE_DIR})
  file(CONFIGURE OUTPUT payload.rc CONTENT "#include \"${CMAKE_SOURCE_DIR}/src/setup/resource.h\"\nIDR_PAYLOAD RCDATA \"@payload@\"\n" @ONLY)
  set_source_files_properties(${CMAKE_BINARY_DIR}/payload.rc PROPERTIES OBJECT_DEPENDS "${payload}")
  target_sources(AtomPlayerSetup PRIVATE ${CMAKE_BINARY_DIR}/payload.rc)
endif()
atom_setup_program(Uninstall)
target_compile_definitions(Uninstall PRIVATE ATOM_UNINSTALLER)

include(tests/setup_preview.cmake OPTIONAL)
