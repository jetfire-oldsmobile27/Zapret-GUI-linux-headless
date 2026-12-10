cmake_minimum_required(VERSION 3.21)

project(ZapretGUI
    VERSION 3.1.2
    DESCRIPTION "Cross-platform GUI and headless manager for zapret (nfqws/winws)"
    LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

option(ZAPRETGUI_BUILD_GUI "Build the minimal Qt Widgets interface" ON)
option(ZAPRETGUI_BUILD_TESTS "Build the C++ test suite" ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Network)
find_package(Threads REQUIRED)
if(NOT WIN32)
    find_package(OpenSSL REQUIRED)
endif()

if(ZAPRETGUI_BUILD_GUI)
    find_package(Qt6 6.2 QUIET COMPONENTS Gui Widgets)
    if(NOT Qt6Widgets_FOUND OR NOT Qt6Gui_FOUND)
        message(WARNING "Qt Widgets not found; building without GUI support")
        set(ZAPRETGUI_BUILD_GUI OFF)
    endif()
endif()

set(ZAPRET_CORE_SOURCES
    src/cli.cpp
    src/core/adaptive_engine.cpp
    src/core/hostlist.cpp
    src/core/log.cpp
    src/core/paths.cpp
    src/core/probe.cpp
    src/core/process.cpp
    src/core/profile.cpp
    src/core/strategy_catalog.cpp
    src/core/targets.cpp
    src/core/types.cpp
)

if(WIN32)
    list(APPEND ZAPRET_CORE_SOURCES src/core/runner_win.cpp)
else()
    list(APPEND ZAPRET_CORE_SOURCES
        src/core/runner.cpp
        src/telegram/aes_ctr.cpp
        src/telegram/mtproto_proxy.cpp
        src/telegram/websocket_client.cpp
    )
endif()

add_library(zapret_core STATIC ${ZAPRET_CORE_SOURCES})
target_include_directories(zapret_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(zapret_core PUBLIC Qt6::Core Qt6::Network Threads::Threads)
if(WIN32)
    target_compile_definitions(zapret_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(zapret_core PUBLIC advapi32)
else()
    target_link_libraries(zapret_core PUBLIC OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(zapret_core PUBLIC ZAPRETGUI_HAS_TELEGRAM=1)
endif()
target_compile_features(zapret_core PUBLIC cxx_std_20)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(zapret_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

add_executable(zapret-gui
    src/main.cpp
    src/headless.cpp
)
target_link_libraries(zapret-gui PRIVATE zapret_core)
target_include_directories(zapret-gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(WIN32)
    configure_file(packaging/zapret-gui.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/zapret-gui.rc @ONLY)
    target_sources(zapret-gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/zapret-gui.rc)
endif()

if(ZAPRETGUI_BUILD_GUI)
    target_sources(zapret-gui PRIVATE
        src/ui/adaptive_worker.cpp
        src/ui/main_window.cpp
    )
    if(NOT WIN32)
        target_sources(zapret-gui PRIVATE src/ui/telegram_dialog.cpp)
    endif()
    target_link_libraries(zapret-gui PRIVATE Qt6::Gui Qt6::Widgets)
    target_compile_definitions(zapret-gui PRIVATE ZAPRETGUI_HAS_GUI=1)
endif()

if(ZAPRETGUI_BUILD_TESTS)
    find_package(Qt6 6.2 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        enable_testing()
        add_executable(zapret-tests
            tests/test_main.cpp
        )
        target_link_libraries(zapret-tests PRIVATE zapret_core Qt6::Test)
        target_include_directories(zapret-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        add_test(NAME zapret-tests COMMAND zapret-tests)
    else()
        message(WARNING "Qt Test not found; tests are disabled")
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS zapret-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY resources/core DESTINATION ${CMAKE_INSTALL_DATADIR}/zapret-gui USE_SOURCE_PERMISSIONS)
install(FILES packaging/zapret-gui.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
        OPTIONAL)
install(FILES packaging/zapret-gui.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/systemd/system
        OPTIONAL)
