cmake_minimum_required(VERSION 3.20)
project(gipin VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets DBus Test)

add_library(gipin_lib STATIC
    src/gipin_core.hpp
    src/gipin_core.cpp
    src/crop_overlay.hpp
    src/crop_overlay.cpp
    src/floating_pin_window.hpp
    src/floating_pin_window.cpp
)
target_include_directories(gipin_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(gipin_lib PUBLIC Qt6::Widgets Qt6::DBus)

add_executable(gipin src/main.cpp)
target_link_libraries(gipin PRIVATE gipin_lib)

enable_testing()
add_executable(test_gipin tests/test_gipin.cpp)
target_link_libraries(test_gipin PRIVATE gipin_lib Qt6::Test)
add_test(NAME test_gipin COMMAND test_gipin)
set_tests_properties(test_gipin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
