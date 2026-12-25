# Adds the measuring program to Trance's own build, whichever engine it has.
function(add_changes)
    add_executable(changes ${REAL_MAC}/changes.cpp)
    target_link_libraries(changes PRIVATE trance_core)
endfunction()
cmake_language(DEFER CALL add_changes)
