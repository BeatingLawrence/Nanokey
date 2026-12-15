cmake_minimum_required(VERSION 3.22)
project(NanoKeyControl VERSION 0.9.0 LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
find_package(hidapi 0.14 REQUIRED CONFIG)
qt_standard_project_setup()

add_library(nanokey_protocol STATIC ../protocol/nanokey_protocol.c)
target_include_directories(nanokey_protocol PUBLIC ../protocol)
add_library(nanokey_client STATIC src/deviceworker.cpp src/deviceworker.h)
target_include_directories(nanokey_client PUBLIC src)
target_link_libraries(nanokey_client PUBLIC Qt6::Core nanokey_protocol)
qt_add_executable(NanoKeyControl MACOSX_BUNDLE WIN32
    src/main.cpp src/mainwindow.cpp src/mainwindow.h src/macrolibrary.cpp src/macrolibrary.h src/macropanel.cpp src/macropanel.h src/macrowidgets.cpp src/macrowidgets.h src/keyboardpreview.cpp src/keyboardpreview.h src/colordialog.cpp src/colordialog.h src/hidbackend.cpp)
target_link_libraries(NanoKeyControl PRIVATE Qt6::Widgets nanokey_client hidapi::hidapi)
set_target_properties(NanoKeyControl PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.nanokey.control"
    MACOSX_BUNDLE_BUNDLE_NAME "NanoKey Control"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    OUTPUT_NAME "NanoKey Control")
function(nanokey_add_logo target)
    qt_add_resources(${target} nanokey_brand
        PREFIX "/brand" BASE "${CMAKE_CURRENT_SOURCE_DIR}/.."
        FILES "${CMAKE_CURRENT_SOURCE_DIR}/../keyboard.png")
    qt_add_resources(${target} nanokey_layout
        PREFIX "/layout" BASE "${CMAKE_CURRENT_SOURCE_DIR}/layouts"
        FILES "${CMAKE_CURRENT_SOURCE_DIR}/layouts/k8-pro.json")
endfunction()
nanokey_add_logo(NanoKeyControl)
if(APPLE)
    set(app_icon "${CMAKE_CURRENT_BINARY_DIR}/nanokey.icns")
    add_custom_command(OUTPUT "${app_icon}"
        COMMAND ${CMAKE_COMMAND}
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/../keyboard.png"
            "-DOUTPUT=${app_icon}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_icon.cmake"
        DEPENDS ../keyboard.png cmake/make_icon.cmake VERBATIM)
    set_source_files_properties("${app_icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(NanoKeyControl PRIVATE "${app_icon}")
    set_target_properties(NanoKeyControl PROPERTIES MACOSX_BUNDLE_ICON_FILE nanokey.icns)
endif()

foreach(target nanokey_protocol nanokey_client NanoKeyControl)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(nanokey_app_tests tests/test_client.cpp ../settings.c)
    target_include_directories(nanokey_app_tests PRIVATE ..)
    target_link_libraries(nanokey_app_tests PRIVATE nanokey_client Qt6::Test)
    add_test(NAME nanokey_app_tests COMMAND nanokey_app_tests)
    qt_add_executable(nanokey_window_tests tests/test_window.cpp src/mainwindow.cpp src/mainwindow.h src/macrolibrary.cpp src/macrolibrary.h src/macropanel.cpp src/macropanel.h src/macrowidgets.cpp src/macrowidgets.h src/keyboardpreview.cpp src/keyboardpreview.h src/colordialog.cpp src/colordialog.h)
    target_link_libraries(nanokey_window_tests PRIVATE nanokey_client Qt6::Widgets Qt6::Test)
    nanokey_add_logo(nanokey_window_tests)
    add_test(NAME nanokey_window_tests COMMAND nanokey_window_tests -platform offscreen)
    qt_add_executable(nanokey_hid_smoke tests/device_smoke.cpp src/hidbackend.cpp)
    target_link_libraries(nanokey_hid_smoke PRIVATE nanokey_client hidapi::hidapi)
endif()

include(GNUInstallDirs)
install(TARGETS NanoKeyControl BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
qt_generate_deploy_app_script(TARGET NanoKeyControl OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR)
install(SCRIPT ${deploy_script})

if(APPLE)
    # Deployment rewrites Mach-O load commands. Sign the completed local bundle,
    # including frameworks/plugins, after all runtime dependencies are copied.
    install(CODE [[
        set(bundle "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/NanoKey Control.app")
        execute_process(COMMAND /usr/bin/codesign --force --deep --sign - --timestamp=none "${bundle}"
            COMMAND_ERROR_IS_FATAL ANY)
        execute_process(COMMAND /usr/bin/codesign --verify --deep --strict "${bundle}"
            COMMAND_ERROR_IS_FATAL ANY)
    ]])
endif()
