cmake_minimum_required(VERSION 3.21)
project(karura2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
# Names each key by the desktop's layout, as the compositor does.
find_package(PkgConfig REQUIRED)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB karura2_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM karura2_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(karura2_core STATIC ${karura2_sources})
target_include_directories(karura2_core PUBLIC src)
target_link_libraries(karura2_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  PkgConfig::XKBCOMMON)
target_compile_options(karura2_core PUBLIC -Wall -Wextra)

add_executable(karura2 src/main.cpp src/resources.qrc)
target_link_libraries(karura2 PRIVATE karura2_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(karura2_tests tests/karura2_tests.cpp src/resources.qrc)
target_link_libraries(karura2_tests PRIVATE karura2_core Qt6::Test)
add_test(NAME karura2_tests COMMAND karura2_tests)
set_tests_properties(karura2_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS karura2 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/karura2.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/karura2.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/karura2)
# The remapping service, as a systemd user unit: under ~/.local it lands in
# ~/.local/share/systemd/user, which systemd searches too.
# The binary's path is filled in at install time, so `--prefix` decides it.
install(CODE "
    set(KARURA2_BINARY \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/karura2\")
    configure_file(\"${CMAKE_CURRENT_SOURCE_DIR}/share/karura2.service.in\" \"${CMAKE_CURRENT_BINARY_DIR}/karura2.service\" @ONLY)
")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/karura2.service DESTINATION ${CMAKE_INSTALL_DATADIR}/systemd/user)
# Only a package's /usr/lib/udev reaches udev; a local install prints it
# with `karura2 udev` for the user to copy into /etc/udev/rules.d.
install(FILES share/70-karura2.rules DESTINATION lib/udev/rules.d)
