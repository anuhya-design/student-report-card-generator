cmake_minimum_required(VERSION 3.16)
project(StudentReportCardGenerator VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
foreach(header httplib.h json.hpp)
    if(NOT EXISTS "${THIRD_PARTY_DIR}/${header}")
        message(FATAL_ERROR "Required third-party header missing: third_party/${header}")
    endif()
endforeach()

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
add_executable(student_report_card ${APP_SOURCES})
set_target_properties(student_report_card PROPERTIES OUTPUT_NAME student_report_card)
target_include_directories(student_report_card PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${THIRD_PARTY_DIR}"
)
if(MSVC)
    target_compile_options(student_report_card PRIVATE /W4)
else()
    target_compile_options(student_report_card PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(WIN32)
    target_link_libraries(student_report_card PRIVATE ws2_32 wsock32)
    if(MINGW)
        target_link_options(student_report_card PRIVATE -static -static-libgcc -static-libstdc++)
        target_link_libraries(student_report_card PRIVATE -Wl,-Bstatic winpthread)
    endif()
else()
    find_package(Threads REQUIRED)
    target_link_libraries(student_report_card PRIVATE Threads::Threads)
endif()

enable_testing()
add_executable(report_service_tests
    tests/report_service_tests.cpp
    src/data_store.cpp
    src/logger.cpp
    src/report_service.cpp
)
target_include_directories(report_service_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${THIRD_PARTY_DIR}"
)
if(MSVC)
    target_compile_options(report_service_tests PRIVATE /W4)
else()
    target_compile_options(report_service_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME report_service_tests COMMAND report_service_tests)
if(WIN32)
    target_link_libraries(report_service_tests PRIVATE ws2_32 wsock32)
else()
    target_link_libraries(report_service_tests PRIVATE Threads::Threads)
endif()
add_custom_target(tests
    COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure
    DEPENDS report_service_tests
    USES_TERMINAL
)
