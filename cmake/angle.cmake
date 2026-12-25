# ANGLE, which draws OpenGL ES with Metal, as Electron ships it: Google gives
# no builds of its own, and building it takes Chromium's tools and an hour or
# more. For a newer one, change the version and the checksum, which is in the
# release's SHASUMS256.txt.
set(ANGLE_ELECTRON 43.10.1)
set(ANGLE_SHA256 6f5c559b4ff713dbb87b38c28b128a2f26b824041bf1188ea8fa41f5188598ba)
set(TRANCE_ANGLE_LIBRARIES "${CMAKE_BINARY_DIR}/angle-${ANGLE_ELECTRON}")
if(NOT EXISTS "${TRANCE_ANGLE_LIBRARIES}/libEGL.dylib")
    set(archive "${CMAKE_BINARY_DIR}/electron.zip")
    message(STATUS "Fetching ANGLE, out of Electron ${ANGLE_ELECTRON} (118 MB)")
    file(DOWNLOAD
        "https://github.com/electron/electron/releases/download/v${ANGLE_ELECTRON}/electron-v${ANGLE_ELECTRON}-darwin-arm64.zip"
        "${archive}" EXPECTED_HASH SHA256=${ANGLE_SHA256} TLS_VERIFY ON)
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${CMAKE_BINARY_DIR}/electron"
        PATTERNS "*/libGLESv2.dylib" "*/libEGL.dylib" "LICENSES.chromium.html")
    file(GLOB_RECURSE found "${CMAKE_BINARY_DIR}/electron/*.dylib" "${CMAKE_BINARY_DIR}/electron/LICENSES.chromium.html")
    file(COPY ${found} DESTINATION "${TRANCE_ANGLE_LIBRARIES}")
    file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/electron" "${archive}")
endif()
