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
    src/gipin_config.hpp
    src/gipin_config.cpp
    src/crop_overlay.hpp
    src/crop_overlay.cpp
    src/floating_pin_window.hpp
    src/floating_pin_window.cpp
)
target_include_directories(gipin_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(gipin_lib PUBLIC Qt6::Widgets)
target_compile_definitions(gipin_lib PUBLIC GIPIN_VERSION="${PROJECT_VERSION}")

# 설치 사용자·AI 에이전트용 안내(설정 파일 위치·편집·적용 방법). 실행 파일과 함께 배포한다.
set(GIPIN_README "${CMAKE_CURRENT_SOURCE_DIR}/docs/readme.txt")

if(UNIX AND NOT APPLE)
    target_sources(gipin_lib PRIVATE src/kwin_geometry.hpp src/kwin_geometry.cpp)
    target_link_libraries(gipin_lib PUBLIC Qt6::DBus)
    target_compile_definitions(gipin_lib PUBLIC GIPIN_HAVE_DBUS=1)
endif()

if(WIN32)
    target_link_libraries(gipin_lib PUBLIC dwmapi)
endif()

if(MSVC)
    target_compile_options(gipin_lib PUBLIC /utf-8)
    target_compile_definitions(gipin_lib PUBLIC NOMINMAX UNICODE _UNICODE)
endif()

if(APPLE)
    enable_language(OBJCXX)
    target_sources(gipin_lib PRIVATE src/mac_window.hpp src/mac_window.mm)
    target_link_libraries(gipin_lib PUBLIC "-framework AppKit" "-framework CoreGraphics")

    # Gipin.app's CFBundleExecutable is the ultra-light pure-C Carbon launcher/hotkey binary
    # so macOS TCC/System Settings identifies it as "Gipin" with the app icon (~5MB idle).
    set(GIPIN_MAC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/icons/Gipin.icns")
    set_source_files_properties(${GIPIN_MAC_ICON} ${GIPIN_README} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")

    add_executable(gipin MACOSX_BUNDLE src/mac_launcher.c ${GIPIN_MAC_ICON} ${GIPIN_README})
    set_target_properties(gipin PROPERTIES
        AUTOMOC OFF
        OUTPUT_NAME Gipin
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
    )
    target_link_libraries(gipin PRIVATE "-framework Carbon")

    add_executable(gipin_ui src/main.cpp)
    set_target_properties(gipin_ui PROPERTIES OUTPUT_NAME GipinUI)
    target_link_libraries(gipin_ui PRIVATE gipin_lib)
    add_dependencies(gipin gipin_ui)
    add_custom_command(TARGET gipin POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:gipin_ui>
            $<TARGET_BUNDLE_CONTENT_DIR:gipin>/MacOS/GipinUI
    )
elseif(WIN32)
    add_executable(gipin WIN32 src/main.cpp cmake/gipin.rc)
    target_link_libraries(gipin PRIVATE gipin_lib)
else()
    add_executable(gipin src/main.cpp)
    target_link_libraries(gipin PRIVATE gipin_lib)
    include(GNUInstallDirs)
    install(TARGETS gipin RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES ${GIPIN_README} DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

if(NOT APPLE)
    # Windows: 실행 파일 옆 readme.txt / Linux 빌드 폴더 실행 시에도 같은 안내를 찾게 한다.
    add_custom_command(TARGET gipin POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${GIPIN_README} $<TARGET_FILE_DIR:gipin>/readme.txt
    )
endif()

enable_testing()
add_executable(test_gipin tests/test_gipin.cpp)
target_link_libraries(test_gipin PRIVATE gipin_lib Qt6::Test)
add_test(NAME test_gipin COMMAND test_gipin)
set_tests_properties(test_gipin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
