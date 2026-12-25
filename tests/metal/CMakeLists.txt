# The engine without the app, to measure it and to compare its pictures:
#   cmake -S tests/metal -B build-metal && cmake --build build-metal
# bench draws with whatever stands behind OpenGL's names here: Metal on macOS
# and the system's OpenGL on Linux. ANGLE=<a checkout of angle-engine> adds
# the same over ANGLE. bench-nothing draws nothing, which leaves the engine's
# own work. window (macOS) checks that Qt's window shows each frame in time.
cmake_minimum_required(VERSION 3.21)
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0)
project(trance_metal_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
string(REPLACE "-O3" "-O2" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
find_package(Qt6 REQUIRED COMPONENTS Core Gui OpenGL Quick)
set(S ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
set(ANGLE "" CACHE PATH "A checkout of angle-engine to compare with")

# The engine with the OpenGL found in a folder; none is Qt's own.
function(engine name folder)
    add_library(engine-${name} STATIC ${S}/engine.cpp ${S}/brush.cpp ${S}/mesh.cpp ${S}/wake.cpp ${S}/shadertext.cpp
        ${S}/expr.cpp ${S}/preset.cpp ${S}/presetdocs.cpp ${S}/audio.cpp ${ARGN})
    if(folder)
        target_include_directories(engine-${name} BEFORE PUBLIC ${folder})
    endif()
    target_include_directories(engine-${name} PUBLIC ${S})
    target_compile_definitions(engine-${name} PUBLIC GL_SILENCE_DEPRECATION)
    target_link_libraries(engine-${name} PUBLIC Qt6::Core Qt6::Gui Qt6::OpenGL Qt6::Quick)
    add_executable(bench-${name} bench.cpp)
    target_link_libraries(bench-${name} PRIVATE engine-${name})
endfunction()

engine(nothing ${CMAKE_CURRENT_SOURCE_DIR}/nothing)
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_FLAGS "${CMAKE_OBJCXX_FLAGS} -fobjc-arc")
    engine(metal ${S}/metal ${S}/metal/metalgl.mm ${S}/metal/shadertranslation.cpp ${S}/metal/metalitem.mm
        ${S}/metal/metalitem.h ${S}/shaderworker.cpp)
    target_link_libraries(engine-metal PUBLIC "-framework Metal" "-framework Foundation")
    target_compile_options(engine-metal PRIVATE -Wall -Wextra -Werror)
    target_compile_definitions(bench-metal PRIVATE COUNTS_WORK)
    add_executable(window window.mm)
    target_link_libraries(window PRIVATE engine-metal)
    if(ANGLE)
        engine(angle ${ANGLE}/src/angle ${ANGLE}/src/angle/angle.cpp)
        target_compile_definitions(engine-angle PRIVATE TRANCE_ANGLE_LIBRARIES="$ENV{ANGLE_LIBS}")
    endif()
else()
    engine(gl "")
endif()
