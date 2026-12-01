cmake_minimum_required(VERSION 3.18)
project(siprtp_probe VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SIPRTP_SANITIZE "Enable ASan + UBSan" OFF)
option(SIPRTP_BUILD_TESTS "Build unit tests" ON)
option(SIPRTP_WITH_CDR "Build with PostgreSQL CDR writer" ON)

add_library(siprtp_core
    src/sip_parser.cpp
    src/sdp_parser.cpp
    src/rtp_analyzer.cpp
    src/call_tracker.cpp
    src/call_registry.cpp
    src/codec_table.cpp
    src/metrics_server.cpp
    src/live_capture.cpp
    src/packet_decode.cpp
    src/worker_pool.cpp
)
target_include_directories(siprtp_core PUBLIC include)
target_compile_options(siprtp_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion)

if(SIPRTP_WITH_CDR)
    find_package(PostgreSQL REQUIRED)
    target_sources(siprtp_core PRIVATE src/cdr_writer.cpp)
    target_include_directories(siprtp_core PUBLIC ${PostgreSQL_INCLUDE_DIRS})
    target_link_libraries(siprtp_core PUBLIC ${PostgreSQL_LIBRARIES})
    target_compile_definitions(siprtp_core PUBLIC SIPRTP_WITH_CDR=1)
endif()

if(SIPRTP_SANITIZE)
    target_compile_options(siprtp_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(siprtp_core PUBLIC -fsanitize=address,undefined)
endif()

find_library(PCAP_LIBRARY pcap REQUIRED)
find_path(PCAP_INCLUDE_DIR pcap.h REQUIRED)

add_executable(siprtp-probe src/main.cpp)
target_link_libraries(siprtp-probe PRIVATE siprtp_core ${PCAP_LIBRARY})
target_include_directories(siprtp-probe PRIVATE ${PCAP_INCLUDE_DIR})
target_compile_options(siprtp-probe PRIVATE -Wall -Wextra -Wpedantic)

if(SIPRTP_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.5.2)
    FetchContent_MakeAvailable(Catch2)
    enable_testing()
    add_executable(unit_tests
        tests/test_sip_parser.cpp
        tests/test_rtp_analyzer.cpp
        tests/test_adaptive_jitter.cpp
        tests/test_live_capture.cpp
        tests/test_spsc_ring.cpp
        tests/test_worker_pool.cpp
        tests/test_sdp_parser.cpp
        tests/test_codec_table.cpp)
    target_link_libraries(unit_tests PRIVATE siprtp_core Catch2::Catch2WithMain)
    add_test(NAME unit COMMAND unit_tests)

    add_executable(live_capture_smoke src/live_capture_smoke.cpp)
    target_link_libraries(live_capture_smoke PRIVATE siprtp_core)
endif()

# TUI binary (optional, requires FTXUI)
option(SIPRTP_BUILD_TUI "Build terminal UI" OFF)
if(SIPRTP_BUILD_TUI)
    include(FetchContent)
    FetchContent_Declare(ftxui
        GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
        GIT_TAG v5.0.0)
    FetchContent_MakeAvailable(ftxui)
    add_executable(siprtp-tui src/tui/main.cpp)
    target_link_libraries(siprtp-tui PRIVATE
        siprtp_core
        ftxui::screen ftxui::dom ftxui::component
        ${PostgreSQL_LIBRARIES})
    target_include_directories(siprtp-tui PRIVATE ${PostgreSQL_INCLUDE_DIRS})
endif()
