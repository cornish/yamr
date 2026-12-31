cmake_minimum_required(VERSION 3.21)

# The version here is the single source of truth: the app's About box,
# the Windows file properties, the macOS bundle, and release tags (vX.Y.Z,
# checked by CI) all derive from it.
project(yamr
    VERSION 0.3.0
    DESCRIPTION "yet another markdown reader - fast, predictable, no bloat"
    HOMEPAGE_URL "https://github.com/cornish/yamr"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 6.8: QStyleHints::setColorScheme.
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets PrintSupport Network Svg)

qt_standard_project_setup()

# md4c (MIT), vendored: the Markdown parser. Only the parser and its entity
# table are used; yamr writes its own HTML for Qt's rich-text engine.
add_library(md4c STATIC
    third_party/md4c/md4c.c
    third_party/md4c/entity.c
)
target_include_directories(md4c PUBLIC third_party/md4c)
target_compile_definitions(md4c PRIVATE MD4C_USE_UTF8)
set_target_properties(md4c PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)

qt_add_executable(yamr
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/DocumentTab.h
    src/DocumentTab.cpp
    src/MarkdownView.h
    src/MarkdownView.cpp
    src/MarkdownRenderer.h
    src/MarkdownRenderer.cpp
    src/CodeHighlighter.h
    src/CodeHighlighter.cpp
    src/FilesPanel.h
    src/FilesPanel.cpp
    src/MarkdownFiles.h
    src/EditorPicker.h
    src/EditorPicker.cpp
    src/ExternalEditor.h
    src/ExternalEditor.cpp
    src/Updater.h
    src/Updater.cpp
    src/BrandBanner.h
    src/BrandBanner.cpp
    src/Icons.h
    src/Icons.cpp
    src/SlidePanel.h
    src/SlidePanel.cpp
    src/WelcomeDialog.h
    src/WelcomeDialog.cpp
)

# Code block highlighting via KDE's KSyntaxHighlighting (LGPL; needs Qt
# 6.10+). Turn off for a minimal build: code blocks then render uncolored.
option(YAMR_SYNTAX_HIGHLIGHTING "Highlight code blocks with KSyntaxHighlighting" ON)
if(YAMR_SYNTAX_HIGHLIGHTING)
    find_package(KF6SyntaxHighlighting REQUIRED)
    target_link_libraries(yamr PRIVATE KF6::SyntaxHighlighting)
    target_compile_definitions(yamr PRIVATE YAMR_HAVE_KSYNTAXHIGHLIGHTING)
endif()

target_compile_definitions(yamr PRIVATE YAMR_VERSION="${PROJECT_VERSION}")

# For testing the updater against a local feed (a JSON file shaped like
# GitHub's releases/latest reply). Empty, the default, means GitHub.
set(YAMR_UPDATE_FEED_URL "" CACHE STRING "Test-only override of the update feed URL")
if(YAMR_UPDATE_FEED_URL)
    target_compile_definitions(yamr PRIVATE UPDATE_FEED_URL="${YAMR_UPDATE_FEED_URL}")
endif()

# App icon, embedded for the window/taskbar at runtime. The PNGs are
# generated from assets/yamr-icon.svg (see "Icon" in README.md).
qt_add_resources(yamr "icons"
    PREFIX "/"
    BASE assets
    FILES
        assets/icons/yamr-16.png
        assets/icons/yamr-24.png
        assets/icons/yamr-32.png
        assets/icons/yamr-48.png
        assets/icons/yamr-64.png
        assets/icons/yamr-128.png
        assets/icons/yamr-256.png
)

# Toolbar and panel icons: Font Awesome Free 7.3.1 SVGs (CC BY 4.0, see
# assets/fa/LICENSE.txt), as in openscope and wsi-viewer.
file(GLOB FA_ICON_FILES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" assets/fa/*.svg)
qt_add_resources(yamr "fa"
    PREFIX "/fa"
    BASE assets/fa
    FILES ${FA_ICON_FILES}
)

if(WIN32)
    # .exe icon (Explorer) and version info (file Properties).
    configure_file(packaging/windows/yamr.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/yamr.rc @ONLY)
    target_sources(yamr PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/yamr.rc)
endif()

if(APPLE)
    # Build the .icns with Apple's iconutil from the master PNG.
    set(YAMR_ICNS ${CMAKE_CURRENT_BINARY_DIR}/yamr.icns)
    add_custom_command(
        OUTPUT ${YAMR_ICNS}
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/make-icns.sh
                ${CMAKE_CURRENT_SOURCE_DIR}/assets/yamr-icon.png ${YAMR_ICNS}
        DEPENDS assets/yamr-icon.png packaging/macos/make-icns.sh
        COMMENT "Generating yamr.icns"
    )
    target_sources(yamr PRIVATE ${YAMR_ICNS})
    set_source_files_properties(${YAMR_ICNS} PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(yamr PROPERTIES
        OUTPUT_NAME yamr
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.cornish.yamr
        MACOSX_BUNDLE_BUNDLE_NAME yamr
        MACOSX_BUNDLE_ICON_FILE yamr.icns
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )
endif()

target_link_libraries(yamr PRIVATE
    md4c
    Qt6::Widgets
    Qt6::PrintSupport
    Qt6::Network
    Qt6::Svg
)

set_target_properties(yamr PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)

# Linux install layout (used to build the AppImage's AppDir).
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS yamr RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/linux/io.github.cornish.yamr.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    foreach(size 16 24 32 48 64 128 256)
        install(FILES assets/icons/yamr-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME io.github.cornish.yamr.png)
    endforeach()
endif()
