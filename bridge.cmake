# Inject only at the top-level project. Build against the host integration
# target so the Vita build and its graphics checks are untouched.
function(add_knulli)
  set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  get_target_property(libs test_app_world LINK_LIBRARIES)
  get_target_property(headers test_app_world INCLUDE_DIRECTORIES)
  add_executable(make-scene "${here}/scene.cpp")
  target_include_directories(make-scene PRIVATE ${headers})
  target_link_libraries(make-scene PRIVATE ${libs})
endfunction()
cmake_language(DEFER CALL add_knulli)
