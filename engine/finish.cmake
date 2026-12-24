# Injected into trellis.cpp's own build through CMAKE_PROJECT_trellis_cpp_INCLUDE, so the
# submodule stays unmodified. It adds one program, meshkiln-finish, linked to the engine's
# library. DEFER: the targets it links to do not exist yet when this file is read.
set(MESHKILN_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}")
function(meshkiln_add_finish)
  add_executable(meshkiln-finish "${MESHKILN_ENGINE_DIR}/finish.cpp")
  target_link_libraries(meshkiln-finish PRIVATE trellis_core)
  set_target_properties(meshkiln-finish PROPERTIES BUILD_RPATH "${GGML_RPATH}")
endfunction()
cmake_language(DEFER CALL meshkiln_add_finish)
