cmake_minimum_required(VERSION 3.22)
project(launchy VERSION 3.0.11 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

include(GNUInstallDirs)

set(LAUNCHY_QT_COMPONENTS Core Gui Widgets Sql)
if(UNIX AND NOT APPLE)
  list(APPEND LAUNCHY_QT_COMPONENTS DBus)
endif()
find_package(Qt6 REQUIRED COMPONENTS ${LAUNCHY_QT_COMPONENTS})

add_library(launchy_core STATIC
  src/core/bookmark_parser.cc
  src/core/calculator.cc
  src/core/clipboard_history.cc
  src/core/emoji_catalog.cc
  src/core/fuzzy_matcher.cc
  src/core/path_browser.cc
  src/core/quicklinks.cc
  src/core/runner_commands.cc
  src/core/search_engine.cc
  src/core/time_date.cc
  src/core/window_position.cc
  src/platform/linux/desktop_entry_parser.cc
  src/platform/linux/recent_files_parser.cc
)
target_include_directories(launchy_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(launchy_core PUBLIC Qt6::Core)
target_compile_options(launchy_core PRIVATE -Wall -Wextra)

if(WIN32)
  add_library(launchy_platform STATIC
    src/platform/windows/win_platform.cc
    src/platform/windows/win_global_hotkey.cc
    src/platform/linux/ipc_server.cc
  )
  target_include_directories(launchy_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(launchy_platform
    PUBLIC
      launchy_core
      Qt6::Core
      Qt6::Gui
      Qt6::Widgets
      shell32
      user32
      ole32
      uuid
      gdi32
  )
else()
  add_library(launchy_platform STATIC
    src/platform/linux/linux_platform.cc
    src/platform/linux/global_shortcuts_portal.cc
    src/platform/linux/ipc_server.cc
  )
  target_include_directories(launchy_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(launchy_platform
    PUBLIC
      launchy_core
      Qt6::Core
      Qt6::Gui
      Qt6::DBus
  )
endif()
target_compile_options(launchy_platform PRIVATE -Wall -Wextra)

set(LAUNCHY_APP_SOURCES
  src/app/config_store.cc
  src/app/history_db.cc
  src/app/translator.cc
  src/ui/icon_cache.cc
  src/ui/preview_pane.cc
  src/ui/result_model.cc
  src/ui/result_delegate.cc
  src/ui/settings_dialog.cc
  src/ui/theme.cc
  src/ui/launcher_window.cc
  src/main.cc
  assets/launchy.qrc
)

if(WIN32)
  set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${CMAKE_CURRENT_BINARY_DIR}")
  add_executable(launchy WIN32 ${LAUNCHY_APP_SOURCES} assets/launchy.rc)
  target_include_directories(launchy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(launchy
    PRIVATE
      launchy_core
      launchy_platform
      Qt6::Widgets
      Qt6::Sql
      user32
  )
  get_target_property(_qt_core_type Qt6::Core TYPE)
  if(_qt_core_type STREQUAL "STATIC_LIBRARY")
    find_package(Qt6 REQUIRED COMPONENTS Svg)
    target_link_libraries(launchy PRIVATE Qt6::Svg)
    qt_import_plugins(launchy
      INCLUDE
        Qt6::QWindowsIntegrationPlugin
        Qt6::QModernWindowsStylePlugin
        Qt6::QSQLiteDriverPlugin
        Qt6::QSvgPlugin
        Qt6::QSvgIconPlugin
        Qt6::QICOPlugin
        Qt6::QJpegPlugin
        Qt6::QGifPlugin
    )
    target_compile_options(launchy_core PRIVATE -ffunction-sections -fdata-sections)
    target_compile_options(launchy_platform PRIVATE -ffunction-sections -fdata-sections)
    target_compile_options(launchy PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(launchy PRIVATE -static -Wl,--gc-sections)
  endif()
else()
  add_executable(launchy ${LAUNCHY_APP_SOURCES})
  target_include_directories(launchy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(launchy
    PRIVATE
      launchy_core
      launchy_platform
      Qt6::Widgets
      Qt6::Sql
      Qt6::DBus
  )
endif()
target_compile_options(launchy PRIVATE -Wall -Wextra)
target_compile_definitions(launchy PRIVATE LAUNCHY_VERSION="${PROJECT_VERSION}")

if(NOT CMAKE_CROSSCOMPILING)
  find_package(GTest REQUIRED)
  enable_testing()
  include(GoogleTest)

  add_executable(launchy_core_tests
    src/ui/result_model.cc
    tests/bookmark_parser_test.cc
    tests/calculator_test.cc
    tests/clipboard_history_test.cc
    tests/desktop_entry_parser_test.cc
    tests/emoji_catalog_test.cc
    tests/fuzzy_matcher_test.cc
    tests/path_browser_test.cc
    tests/quicklinks_test.cc
    tests/recent_files_parser_test.cc
    tests/result_model_test.cc
    tests/runner_commands_test.cc
    tests/search_engine_test.cc
    tests/time_date_test.cc
    tests/window_position_test.cc
  )
  target_include_directories(launchy_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(launchy_core_tests
    PRIVATE
      launchy_core
      GTest::gtest_main
  )
  target_compile_options(launchy_core_tests PRIVATE -Wall -Wextra)

  gtest_discover_tests(launchy_core_tests)

  add_executable(launchy_integration_tests
    src/app/config_store.cc
    src/app/history_db.cc
    src/app/translator.cc
    tests/integration_test_main.cc
    tests/autostart_test.cc
    tests/catalog_scan_test.cc
    tests/config_store_test.cc
    tests/history_db_test.cc
    tests/ipc_server_test.cc
    tests/translator_test.cc
  )
  target_include_directories(launchy_integration_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(launchy_integration_tests
    PRIVATE
      launchy_core
      launchy_platform
      Qt6::Sql
      GTest::gtest
  )
  target_compile_options(launchy_integration_tests PRIVATE -Wall -Wextra)

  gtest_discover_tests(launchy_integration_tests)
endif()

if(UNIX AND NOT APPLE)
  set(LAUNCHY_EXEC_PATH "launchy")
  configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/net.launchy.Launchy.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/net.launchy.Launchy.desktop
    @ONLY
  )
  configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/net.launchy.Launchy.autostart.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/net.launchy.Launchy.autostart.desktop
    @ONLY
  )

  install(TARGETS launchy RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/net.launchy.Launchy.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
  )
  install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/net.launchy.Launchy.autostart.desktop
    DESTINATION /etc/xdg/autostart
    RENAME net.launchy.Launchy.desktop
  )
  install(
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/assets/net.launchy.Launchy.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
  )

  set(CPACK_GENERATOR "DEB")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
  set(CPACK_PACKAGE_NAME "launchy")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_PACKAGE_CONTACT "Launchy Maintainers <maintainers@launchy.net>")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Modern fast keyboard launcher for Linux")
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt6sql6-sqlite")
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-svg-plugins, qt6-wayland")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  include(CPack)
endif()
