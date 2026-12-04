cmake_minimum_required(VERSION 3.22.1)
project(mcap_replayer_for_ecal VERSION 1.0.0 LANGUAGES CXX)

option(RECORDPLAYER_ENABLE_ECAL "Build the eCAL publisher" OFF)
set(RECORDPLAYER_ECAL_VERSION "5.13" CACHE STRING "eCAL SDK version (5.13 or 6.1)")
set_property(CACHE RECORDPLAYER_ECAL_VERSION PROPERTY STRINGS "5.13" "6.1")
list(PREPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
find_package(lz4 REQUIRED)
find_package(zstd REQUIRED)
find_package(Threads REQUIRED)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
# Declare the transitive MCAP source first so its tarball is verified by hash.
FetchContent_Declare(mcap
    URL https://codeload.github.com/foxglove/mcap/tar.gz/refs/tags/releases/cpp/v1.4.0
    URL_HASH SHA256=64ff3e51119f37ffcfaf9deecbd987a7cb4d4d9035d74a3fd3773395a470fda1)
FetchContent_Declare(mcap_builder
    GIT_REPOSITORY https://github.com/olympus-robotics/mcap_builder.git
    GIT_TAG d6f3662b7204341797eaeca5ff97b8f659d02bda)
FetchContent_MakeAvailable(mcap_builder)

add_library(recordplayer_transport STATIC src/io/fragment_protocol.cpp src/utils/topic_queue.cpp)
target_include_directories(recordplayer_transport PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_features(recordplayer_transport PUBLIC cxx_std_20)
target_link_libraries(recordplayer_transport PUBLIC Threads::Threads)

add_executable(mcap-player
    src/main.cpp src/config/command_line_parser.cpp src/core/player.cpp
    src/interfaces/cli_interface.cpp src/io/mcap_reader.cpp src/publishers/console_publisher.cpp)
target_include_directories(mcap-player PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_features(mcap-player PRIVATE cxx_std_20)
target_link_libraries(mcap-player PRIVATE mcap recordplayer_transport)
target_compile_definitions(mcap-player PRIVATE RECORDPLAYER_VERSION="${PROJECT_VERSION}")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mcap-player PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(RECORDPLAYER_ENABLE_ECAL)
    if(RECORDPLAYER_ECAL_VERSION STREQUAL "6.1")
        find_package(eCAL 6.1...<6.2 CONFIG REQUIRED)
        set(RECORDPLAYER_ECAL_API RECORDPLAYER_ECAL6=1)
    elseif(RECORDPLAYER_ECAL_VERSION STREQUAL "5.13")
        find_package(eCAL 5.13...<6 CONFIG REQUIRED)
    else()
        message(FATAL_ERROR "RECORDPLAYER_ECAL_VERSION must be 5.13 or 6.1")
    endif()
    target_sources(mcap-player PRIVATE src/publishers/ecal_publisher.cpp)
    target_link_libraries(mcap-player PRIVATE eCAL::core)
    target_compile_definitions(mcap-player PRIVATE RECORDPLAYER_ENABLE_ECAL=1 ${RECORDPLAYER_ECAL_API})
    add_executable(mcap-fragment-receiver tools/fragment_receiver.cpp)
    target_compile_definitions(mcap-fragment-receiver PRIVATE ${RECORDPLAYER_ECAL_API})
    target_link_libraries(mcap-fragment-receiver PRIVATE recordplayer_transport eCAL::core)
endif()

include(GNUInstallDirs)
install(TARGETS mcap-player
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT recordplayer)
if(RECORDPLAYER_ENABLE_ECAL)
    install(TARGETS mcap-fragment-receiver
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT recordplayer)
endif()
install(FILES LICENSE NOTICE.md
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/mcap-player" COMPONENT recordplayer)
install(DIRECTORY licenses/
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/mcap-player/licenses" COMPONENT recordplayer)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(recordplayer-transport-smoke tests/transport_smoke.cpp)
    target_link_libraries(recordplayer-transport-smoke PRIVATE recordplayer_transport)
    add_test(NAME recordplayer-transport-smoke COMMAND recordplayer-transport-smoke)
    set_tests_properties(recordplayer-transport-smoke PROPERTIES TIMEOUT 10)
    add_executable(recordplayer-fixture tests/make_fixture.cpp)
    target_compile_features(recordplayer-fixture PRIVATE cxx_std_17)
    target_link_libraries(recordplayer-fixture PRIVATE mcap)
    if(RECORDPLAYER_ENABLE_ECAL)
        add_executable(recordplayer-ecal-subscriber tests/ecal_subscriber.cpp)
        target_compile_features(recordplayer-ecal-subscriber PRIVATE cxx_std_17)
        target_link_libraries(recordplayer-ecal-subscriber PRIVATE eCAL::core Threads::Threads)
        target_compile_definitions(recordplayer-ecal-subscriber PRIVATE ${RECORDPLAYER_ECAL_API})
        set(ECAL_TEST_TOOLS "$<TARGET_FILE:recordplayer-ecal-subscriber>" "$<TARGET_FILE:mcap-fragment-receiver>")
    endif()
    add_test(NAME recordplayer-smoke COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/smoke.py"
        "$<TARGET_FILE:mcap-player>" "$<TARGET_FILE:recordplayer-fixture>" ${ECAL_TEST_TOOLS})
    set_tests_properties(recordplayer-smoke PROPERTIES TIMEOUT 25)
endif()
