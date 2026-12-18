cmake_minimum_required(VERSION 3.21)
project(frog-tarball VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Network
    Xml
    Concurrent
    Svg
)
find_package(Qt6 OPTIONAL_COMPONENTS Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)

add_library(frog_tarball_core STATIC
    src/core/Version.h
    src/core/Version.cpp
    src/core/Paths.h
    src/core/Paths.cpp
    src/core/AsarReader.h
    src/core/AsarReader.cpp
    src/core/AppRegistry.h
    src/core/AppRegistry.cpp
    src/core/ReleaseFetcher.h
    src/core/ReleaseFetcher.cpp
    src/core/ArchiveExtractor.h
    src/core/ArchiveExtractor.cpp
    src/core/ProcessCheck.h
    src/core/ProcessCheck.cpp
    src/core/DependencyChecker.h
    src/core/DependencyChecker.cpp
    src/core/DesktopIntegration.h
    src/core/DesktopIntegration.cpp
    src/core/AppManager.h
    src/core/AppManager.cpp
)

target_include_directories(frog_tarball_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

set(FROG_TARBALL_VERSION_STRING "" CACHE STRING "Override display version (defaults to PROJECT_VERSION)")
if(FROG_TARBALL_VERSION_STRING STREQUAL "")
    set(_frog_tarball_effective_version "${PROJECT_VERSION}")
else()
    set(_frog_tarball_effective_version "${FROG_TARBALL_VERSION_STRING}")
endif()

target_compile_definitions(frog_tarball_core PUBLIC
    FROG_TARBALL_VERSION="${_frog_tarball_effective_version}"
)

target_link_libraries(frog_tarball_core PUBLIC
    Qt6::Core
    Qt6::Network
    Qt6::Xml
    Qt6::Concurrent
    PkgConfig::LIBARCHIVE
)

target_compile_options(frog_tarball_core PRIVATE
    -Wall -Wextra -Wpedantic
)

add_library(frog_tarball_gui STATIC
    src/gui/GuiWidgets.h
    src/gui/GuiWidgets.cpp
    src/gui/AppListDelegate.h
    src/gui/AppListDelegate.cpp
    src/gui/AppDetailWidget.h
    src/gui/AppDetailWidget.cpp
    src/gui/SettingsDialog.h
    src/gui/SettingsDialog.cpp
    src/gui/MainWindow.h
    src/gui/MainWindow.cpp
)

target_link_libraries(frog_tarball_gui PUBLIC
    frog_tarball_core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
)

target_compile_options(frog_tarball_gui PRIVATE
    -Wall -Wextra -Wpedantic
)

add_executable(frog-tarball
    src/main.cpp
    assets/resources.qrc
)

target_link_libraries(frog-tarball PRIVATE
    frog_tarball_gui
)

target_compile_options(frog-tarball PRIVATE
    -Wall -Wextra -Wpedantic
)

include(GNUInstallDirs)
install(TARGETS frog-tarball RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES assets/frog-tarball.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/frog-tarball.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(Qt6Test_FOUND)
    enable_testing()
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE
        frog_tarball_core
        Qt6::Test
    )
    target_compile_options(test_core PRIVATE
        -Wall -Wextra -Wpedantic
    )
    add_test(NAME test_core COMMAND test_core)

    add_executable(test_gui
        tests/test_gui.cpp
        assets/resources.qrc
    )
    target_link_libraries(test_gui PRIVATE
        frog_tarball_gui
        Qt6::Test
    )
    target_compile_options(test_gui PRIVATE
        -Wall -Wextra -Wpedantic
    )
    add_test(NAME test_gui COMMAND test_gui)
endif()
