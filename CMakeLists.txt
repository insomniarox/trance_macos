cmake_minimum_required(VERSION 3.21)

# macOS 15: before it, listening to other programs has faults Apple mended
# there. Set before project(), which reads it; other systems pass it over.
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "The oldest macOS to run on")

# The one place the version is written. A release is tagged v and this, and
# the Windows installer and the program's file details take it from here.
project(trance VERSION 0.5.2 LANGUAGES CXX)

# Popups drawn inside the window (Popup.popupType) came in Qt 6.8, and the
# smooth icons (Shape.CurveRenderer) in 6.6; QML a Qt before them can't load.
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 OpenGL Network)
if(Qt6_VERSION VERSION_LESS 6.8.0)
    message(FATAL_ERROR "Trance needs Qt 6.8 or newer; this is Qt ${Qt6_VERSION}.")
endif()
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()
# Qt's defaults as of 6.8, the oldest Qt Trance builds with: among them, QML
# modules under qrc:/qt/qml, where the engine looks for them.
qt_standard_project_setup(REQUIRES 6.8)
# How CMake 3.29+ trims libraries named twice on a link line, by what the
# linker needs: the NEW way. Qt 6.8 forces the OLD way on every target it
# makes unless asked, and newer CMake warns that OLD is going away, which
# would break the build once it has; Qt 6.9 and later leave it to us.
set(QT_FORCE_CMP0156_TO_NEW ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Release unless asked otherwise" FORCE)
endif()

# build/compile_commands.json, from which editors (clangd) know the flags.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTORCC ON)
# C++20 on Windows, for C++/WinRT, which the media controls are asked
# through: under C++17 it leans on a coroutine header Microsoft is taking
# away.
set(CMAKE_CXX_STANDARD 17)
if(WIN32)
    set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Not with -ffast-math or /fp:fast: the engine and formulas rely on NaN
# comparing unequal to everything, as the standard has it. -O2, as qmake
# built it, rather than CMake's -O3.
if(MSVC)
    # Every core, which Microsoft's compiler keeps to one of unless asked.
    add_compile_options(/W3 /MP)
else()
    add_compile_options(-Wall -Wextra)
    string(REPLACE "-O3" "-O2" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
endif()

# A sanitizer build, as the presets in CMakePresets.json make: thread, or
# address;undefined. Not with MSVC.
set(TRANCE_SANITIZE "" CACHE STRING "Sanitizers to build with: thread, or address;undefined")
if(TRANCE_SANITIZE AND NOT MSVC)
    list(JOIN TRANCE_SANITIZE "," TRANCE_SANITIZE_FLAGS)
    add_compile_options(-fsanitize=${TRANCE_SANITIZE_FLAGS} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${TRANCE_SANITIZE_FLAGS})
endif()
# Built against a Qt made for ThreadSanitizer, Qt's own handoffs are checked
# rather than announced (see src/tsan.h).
option(TRANCE_TSAN_ANNOTATIONS "Announce Qt's handoffs to ThreadSanitizer" ON)
if(NOT TRANCE_TSAN_ANNOTATIONS)
    add_compile_definitions(TRANCE_NO_TSAN_ANNOTATIONS)
endif()

# Everything but main(), built once for the program and the tests, and the
# backing library of the QML module below. Each main() calls
# Q_INIT_RESOURCE(resources), or the linker would leave the presets out:
# nothing else refers to them by name.
add_library(trance_core STATIC
    src/audio.cpp src/audio.h
    src/audiocapture.cpp src/audiocapture.h
    src/app.cpp src/app.h
    src/audioinput.cpp src/audioinput.h
    src/awake.h
    src/brush.cpp src/brush.h
    src/catalog.cpp src/catalog.h
    src/desktop.cpp src/desktop.h
    src/editor.cpp src/editor.h
    src/cli.cpp src/cli.h
    src/engine.cpp src/engine.h
    src/expr.cpp src/expr.h
    src/folders.h
    src/library.cpp src/library.h
    src/mesh.cpp src/mesh.h
    src/nowplaying.cpp src/nowplaying.h
    src/preset.cpp src/preset.h
    src/qmlsingletons.h
    src/presetdocs.cpp
    src/remote.cpp src/remote.h
    src/requirements.h
    src/rotation.cpp src/rotation.h
    src/settings.cpp src/settings.h
    src/shadertext.cpp src/shadertext.h
    src/shaderworker.cpp src/shaderworker.h
    src/show.cpp src/show.h
    src/theme.cpp src/theme.h
    src/tsan.h
    src/visualizeritem.cpp src/visualizeritem.h
    src/wake.cpp src/wake.h
    src/resources.qrc)
target_include_directories(trance_core PUBLIC src)
target_link_libraries(trance_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Network)

# What differs by system: how the music is heard, who says what is playing,
# and the desktop the corners are taken from.
if(WIN32)
    target_sources(trance_core PRIVATE src/audiocapture_wasapi.cpp src/awake_windows.cpp src/nowplaying_smtc.cpp)
    # What Windows' sound is reached through, and its media controls.
    target_link_libraries(trance_core PUBLIC ole32 mmdevapi avrt oleaut32 runtimeobject user32 shell32)
    # M_PI and its like, which Microsoft's <cmath> keeps back unless asked,
    # and no min and max macros from its windows.h.
    target_compile_definitions(trance_core PUBLIC _USE_MATH_DEFINES NOMINMAX)
elseif(APPLE)
    target_sources(trance_core PRIVATE src/audiocapture_macos.cpp src/awake_macos.cpp src/nowplaying_macos.cpp)
    target_link_libraries(trance_core PUBLIC "-framework CoreFoundation" "-framework IOKit")
    # The engine draws through ANGLE, by files named as Qt's OpenGL headers,
    # which have to be found before those (see src/angle/angle.h).
    enable_language(OBJCXX)
    include(cmake/angle.cmake)
    target_include_directories(trance_core BEFORE PUBLIC src/angle)
    target_sources(trance_core PRIVATE
        src/angle/angle.cpp src/angle/angle.h src/angle/angleitem.mm src/angle/angleitem.h)
    set_source_files_properties(src/angle/angleitem.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    set_source_files_properties(src/angle/angle.cpp PROPERTIES
        COMPILE_DEFINITIONS TRANCE_ANGLE_LIBRARIES="${TRANCE_ANGLE_LIBRARIES}")
    target_link_libraries(trance_core PUBLIC "-framework Metal" "-framework Foundation")
    # Apple's own OpenGL header, for the types and names, marks every call as
    # deprecated, a warning a line.
    target_compile_definitions(trance_core PUBLIC GL_SILENCE_DEPRECATION)
else()
    target_sources(trance_core PRIVATE
        src/audiocapture_pipewire.cpp src/awake_freedesktop.cpp src/nowplaying_mpris.cpp src/theme_hyprland.cpp)
    # PipeWire itself, which Trance listens and plays the demo track through.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    target_link_libraries(trance_core PUBLIC Qt6::DBus PRIVATE PkgConfig::PIPEWIRE)
    # The desktop's layers, for trance wallpaper and trance screensaver.
    # Without layer-shell-qt Trance builds without the two, and says so when
    # asked for them.
    find_package(LayerShellQt QUIET)
    pkg_check_modules(WAYLAND QUIET IMPORTED_TARGET wayland-client)
    if(LayerShellQt_FOUND AND WAYLAND_FOUND)
        target_link_libraries(trance_core PRIVATE LayerShellQt::Interface PkgConfig::WAYLAND)
        target_compile_definitions(trance_core PRIVATE TRANCE_LAYER_SHELL)
    else()
        message(STATUS "No layer-shell-qt: building without trance wallpaper and trance screensaver")
    endif()
endif()

# The window, as the QML module Trance, compiled ahead and with its types
# known to qmllint (cmake --build build --target all_qmllint). Each file is
# at qrc:/qt/qml/Trance/<name>, whatever folder it is kept in; the presets
# and the rest of the data stay in resources.qrc, at the paths they had.
set(TRANCE_QML
    src/AboutOverlay.qml
    src/CodeField.qml
    src/CompactField.qml
    src/ControlBar.qml
    src/DebugOverlay.qml
    src/EditorPanel.qml
    src/Glyph.qml
    src/HelpOverlay.qml
    src/HelpTip.qml
    src/IconButton.qml
    src/LayerCard.qml
    src/LevelMeter.qml
    src/LiveText.qml
    src/Logo.qml
    src/Main.qml
    src/ParamRow.qml
    src/Picker.qml
    src/PopupDialog.qml
    src/PopupMenu.qml
    src/PresetBrowser.qml
    src/SettingBox.qml
    src/SettingsPanel.qml
    src/SidePanel.qml
    src/TextButton.qml
    src/Toggle.qml
    src/Ui.qml
    src/ValueSlider.qml)
foreach(file IN LISTS TRANCE_QML)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
set_source_files_properties(src/Ui.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# In a static library, the module's types reach the engine through a static
# plugin, which each main() names with Q_IMPORT_QML_PLUGIN(TrancePlugin).
# Under a sanitizer the QML is read as it is, not compiled ahead into C++:
# checking that code of Qt's making took a third or more of the build. The
# other builds have it, and their tests run it.
set(TRANCE_QML_OPTIONS "")
if(TRANCE_SANITIZE)
    set(TRANCE_QML_OPTIONS NO_CACHEGEN)
endif()
qt_add_qml_module(trance_core
    URI Trance
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Trance"
    QML_FILES ${TRANCE_QML}
    ${TRANCE_QML_OPTIONS})

# A stock Qt's thread joins, made visible to ThreadSanitizer (see the file).
# In each program itself: from a static library the linker would leave it
# out, as only Qt's shared library asks for it.
set(TRANCE_TSAN_SHIM "")
if("thread" IN_LIST TRANCE_SANITIZE)
    set(TRANCE_TSAN_SHIM src/tsan_shim.cpp)
endif()

add_executable(trance src/main.cpp ${TRANCE_TSAN_SHIM})
target_link_libraries(trance PRIVATE trance_core trance_coreplugin)
target_compile_definitions(trance PRIVATE TRANCE_VERSION="${PROJECT_VERSION}")
if(WIN32)
    # A console program, so that a shell waits for a command and gets its
    # output; the manifest keeps Windows from opening a console for the
    # window. The icon and what Explorer's Details tab and Task Manager call
    # the program come from the resource script.
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/pkgbuild/trance.ico" TRANCE_ICON_RC)
    string(REPLACE "\\" "\\\\" TRANCE_ICON_RC "${TRANCE_ICON_RC}")
    configure_file(pkgbuild/trance.rc.in trance.rc @ONLY)
    target_sources(trance PRIVATE pkgbuild/trance.manifest "${CMAKE_BINARY_DIR}/trance.rc")
endif()

# make install, for where there is no package: cmake --install build, with
# CMAKE_INSTALL_PREFIX=/usr to move it from /usr/local.
install(TARGETS trance RUNTIME DESTINATION bin)
if(UNIX AND NOT APPLE)
    install(FILES pkgbuild/trance.desktop DESTINATION share/applications)
    install(FILES pkgbuild/trance.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()

# The package builds without them.
option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    # One binary, its test bodies split by subject so that a change to one
    # compiles only that file; tests.h declares them all.
    add_executable(trance_tests tests/tests.h tests/presets.cpp tests/music.cpp tests/filters.cpp
        tests/drawing.cpp tests/rates.cpp tests/mashups.cpp tests/show.cpp tests/commands.cpp
        tests/window.cpp ${TRANCE_TSAN_SHIM})
    target_link_libraries(trance_tests PRIVATE trance_core trance_coreplugin Qt6::Test)
    if(APPLE)
        target_sources(trance_tests PRIVATE tests/metal.mm)
        set_source_files_properties(tests/metal.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc SKIP_PRECOMPILE_HEADERS ON)
    endif()
    # Each test file would otherwise compile tests.h's headers again (3.2 s);
    # precompiled, a change to one file rebuilds in 3-5 s instead of 6-8.
    target_precompile_headers(trance_tests PRIVATE tests/tests.h)
    # Where the README is, so the counts it gives can be checked, and the
    # version, which the Arch package has to give too.
    target_compile_definitions(trance_tests PRIVATE TRANCE_ROOT="${CMAKE_SOURCE_DIR}" TRANCE_VERSION="${PROJECT_VERSION}")
    set_target_properties(trance_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME trance_tests COMMAND trance_tests)
    # Qt's stand-in for a display has no OpenGL on macOS.
    if(NOT APPLE)
        set_tests_properties(trance_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
    endif()
endif()
