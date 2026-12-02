cmake_minimum_required(VERSION 3.20)
project(gipin VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Test)
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()

add_library(gipin_lib STATIC
    src/gipin_core.hpp
    src/gipin_core.cpp
    src/crop_overlay.hpp
    src/crop_overlay.cpp
    src/floating_pin_window.hpp
    src/floating_pin_window.cpp
)
target_include_directories(gipin_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(gipin_lib PUBLIC Qt6::Widgets)

if(UNIX AND NOT APPLE)
    target_link_libraries(gipin_lib PUBLIC Qt6::DBus)
    target_compile_definitions(gipin_lib PUBLIC GIPIN_HAVE_DBUS=1)
endif()

if(MSVC)
    target_compile_options(gipin_lib PUBLIC /utf-8)
    target_compile_definitions(gipin_lib PUBLIC NOMINMAX UNICODE _UNICODE)
endif()

if(APPLE)
    enable_language(OBJC OBJCXX)
    target_sources(gipin_lib PRIVATE src/mac_window.hpp src/mac_window.mm)
    target_link_libraries(gipin_lib PUBLIC "-framework AppKit")
endif()

add_executable(gipin MACOSX_BUNDLE WIN32 src/main.cpp)
target_link_libraries(gipin PRIVATE gipin_lib)

if(APPLE)
    set_target_properties(gipin PROPERTIES
        OUTPUT_NAME Gipin
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
    )
    # Minimal pure-ObjC Carbon hotkey listener (no Qt linkage, minimal idle RSS).
    add_executable(gipin-hotkey src/mac_hotkey_daemon.m)
    set_target_properties(gipin-hotkey PROPERTIES AUTOMOC OFF)
    target_link_libraries(gipin-hotkey PRIVATE "-framework AppKit" "-framework Carbon")
    add_dependencies(gipin-hotkey gipin)
    add_custom_command(TARGET gipin-hotkey POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gipin-hotkey>
            $<TARGET_BUNDLE_CONTENT_DIR:gipin>/MacOS/gipin-hotkey
    )
endif()

enable_testing()
add_executable(test_gipin tests/test_gipin.cpp)
target_link_libraries(test_gipin PRIVATE gipin_lib Qt6::Test)
add_test(NAME test_gipin COMMAND test_gipin)
set_tests_properties(test_gipin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
