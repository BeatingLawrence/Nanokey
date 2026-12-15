cmake_minimum_required(VERSION 3.22)
project(usb_hid_host_tests LANGUAGES C)
enable_testing()
option(USB_HID_SANITIZERS "Enable address/undefined behavior sanitizers" ON)
function(hid_test target source)
    add_executable(${target} ${source} ../usb/usb_hid.c ../usb/usb_hid_descriptors.c)
    target_include_directories(${target} PRIVATE ../usb)
    target_compile_definitions(${target} PRIVATE USB_HID_SERIAL="test-0001")
    target_compile_features(${target} PRIVATE c_std_11)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
    if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
    add_test(NAME ${target} COMMAND ${target})
endfunction()
hid_test(usb_hid_tests test_usb_hid.c)
hid_test(usb_hid_long_string_tests test_usb_hid.c)
target_compile_definitions(usb_hid_long_string_tests PRIVATE
    USB_HID_PRODUCT="012345678901234567890123456789012345678901234567890123456789012")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME usb_hid_hal_patch_contract_tests
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/test_hal_patch_contract.py"
            "${CMAKE_C_COMPILER}" "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../usb")
set(PCD_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_pcd.c")
set(PCD_HOST_IRQ "${CMAKE_CURRENT_BINARY_DIR}/hal_pcd_irq.c")
add_custom_command(OUTPUT "${PCD_HOST_IRQ}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/extract_pcd_irq.py"
            "${PCD_SOURCE}" "${PCD_HOST_IRQ}"
    DEPENDS "${PCD_SOURCE}" extract_pcd_irq.py VERBATIM)
hid_test(usb_hid_stm32_pcd_tests test_stm32_pcd.c)
target_sources(usb_hid_stm32_pcd_tests PRIVATE ../usb/usb_hid_stm32_pcd.c
    pcd_model/hal_model.c "${PCD_HOST_IRQ}")
target_include_directories(usb_hid_stm32_pcd_tests BEFORE PRIVATE pcd_model)
target_compile_definitions(usb_hid_stm32_pcd_tests PRIVATE
    USB_HID_PRODUCT="012345678901234567890123456789012345678901234567890123456789012")

add_executable(nanokey_usb_keyboard_tests test_usb_keyboard.c ../keyboard_reports.c ../usb_keyboard.c)
target_include_directories(nanokey_usb_keyboard_tests PRIVATE .. ../usb)
target_compile_features(nanokey_usb_keyboard_tests PRIVATE c_std_11)
target_compile_options(nanokey_usb_keyboard_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nanokey_usb_keyboard_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nanokey_usb_keyboard_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME nanokey_usb_keyboard_tests COMMAND nanokey_usb_keyboard_tests)


add_executable(nanokey_management_tests test_management.c ../settings.c
    ../usb_management.c ../protocol/nanokey_protocol.c)
target_include_directories(nanokey_management_tests PRIVATE .. ../usb)
target_compile_features(nanokey_management_tests PRIVATE c_std_11)
target_compile_options(nanokey_management_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nanokey_management_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nanokey_management_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME nanokey_management_tests COMMAND nanokey_management_tests)

add_executable(nanokey_color_store_tests test_color_store.c ../settings_store.c
    ../key_lighting.c ../protocol/nanokey_protocol.c)
target_include_directories(nanokey_color_store_tests PRIVATE ..)
target_compile_features(nanokey_color_store_tests PRIVATE c_std_11)
target_compile_options(nanokey_color_store_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nanokey_color_store_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nanokey_color_store_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME nanokey_color_store_tests COMMAND nanokey_color_store_tests)

add_executable(nanokey_macro_player_tests test_macro_player.c ../macro_player.c ../protocol/nanokey_protocol.c)
target_include_directories(nanokey_macro_player_tests PRIVATE .. ../usb)
target_compile_features(nanokey_macro_player_tests PRIVATE c_std_11)
target_compile_options(nanokey_macro_player_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nanokey_macro_player_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nanokey_macro_player_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME nanokey_macro_player_tests COMMAND nanokey_macro_player_tests)

add_test(NAME nanokey_key_geometry_tests
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/../tools/generate_key_geometry.py" --check)

add_executable(nanokey_lighting_tests test_lighting.c ../key_lighting.c ../led_output.c ../protocol/nanokey_protocol.c)
target_include_directories(nanokey_lighting_tests PRIVATE ..)
target_compile_features(nanokey_lighting_tests PRIVATE c_std_11)
target_compile_options(nanokey_lighting_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -UNDEBUG)
if(USB_HID_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nanokey_lighting_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nanokey_lighting_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME nanokey_lighting_tests COMMAND nanokey_lighting_tests)
