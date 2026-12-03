cmake_minimum_required(VERSION 3.15)
set(CMAKE_CXX_STANDARD 23)

message(STATUS "--- Build Information ---") 
message(STATUS "C Compiler: ${CMAKE_C_COMPILER}") 
message(STATUS "C++ Compiler: ${CMAKE_CXX_COMPILER}") 
message(STATUS "Compiler ID: ${CMAKE_CXX_COMPILER_ID}") 
message(STATUS "Compiler Ver: ${CMAKE_CXX_COMPILER_VERSION}") 
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}") 
message(STATUS "C++ Flags: ${CMAKE_CXX_FLAGS}") 
message(STATUS "-------------------------")

project(trade-settlement LANGUAGES CXX)

option(ENABLE_TSAN "Enable ThreadSanitizer" OFF)

add_subdirectory(external/googletest)

add_executable(trade_settlement 
                main.cpp)

add_executable(testing test.cpp)

target_link_libraries(testing PRIVATE gtest_main)
include(GoogleTest)
gtest_discover_tests(testing)
enable_testing()

if(ENABLE_TSAN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(trade_settlement PRIVATE -fsanitize=thread -g -O1)
        target_link_options(trade_settlement PRIVATE -fsanitize=thread)
    else()
        message(WARNING "ThreadSanitizer is only supported with GCC or Clang.")
    endif()
endif()

