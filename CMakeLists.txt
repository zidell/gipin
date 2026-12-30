cmake_minimum_required(VERSION 3.20)
project(gipin VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
# 트레이 아이콘은 실행 파일에 넣는다(배포본에는 테마 아이콘이 없다).
set(CMAKE_AUTORCC ON)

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
    src/hotkey.hpp
    src/hotkey.cpp
    src/autostart.hpp
    src/autostart.cpp
    src/settings_dialog.hpp
    src/settings_dialog.cpp
    src/tray_app.hpp
    src/tray_app.cpp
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
    target_link_libraries(gipin_lib PUBLIC "-framework AppKit" "-framework CoreGraphics" "-framework Carbon")

    # 실행 파일 하나가 메뉴바 상주·캡처를 모두 맡아 macOS 권한 화면에 Gipin 하나로 표시된다.
    set(GIPIN_MAC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/icons/Gipin.icns")
    set_source_files_properties(${GIPIN_MAC_ICON} ${GIPIN_README} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")

    add_executable(gipin MACOSX_BUNDLE src/main.cpp icons/gipin.qrc ${GIPIN_MAC_ICON} ${GIPIN_README})
    set_target_properties(gipin PROPERTIES
        OUTPUT_NAME Gipin
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
    )
    target_link_libraries(gipin PRIVATE gipin_lib)
elseif(WIN32)
    add_executable(gipin WIN32 src/main.cpp icons/gipin.qrc cmake/gipin.rc)
    target_link_libraries(gipin PRIVATE gipin_lib)
else()
    add_executable(gipin src/main.cpp icons/gipin.qrc)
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
add_executable(test_gipin tests/test_gipin.cpp icons/gipin.qrc)
target_link_libraries(test_gipin PRIVATE gipin_lib Qt6::Test)
add_test(NAME test_gipin COMMAND test_gipin)
set_tests_properties(test_gipin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
