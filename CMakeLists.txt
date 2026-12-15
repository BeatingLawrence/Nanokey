cmake_minimum_required(VERSION 3.22)

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME Nanokey)

# Include toolchain file
include("cmake/gcc-arm-none-eabi.cmake")

project(${CMAKE_PROJECT_NAME} LANGUAGES C ASM)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Core project settings
message("Build type: " ${CMAKE_BUILD_TYPE})

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "firmware")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(nanokey_geometry_check
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_key_geometry.py" --check
    COMMENT "Checking physical key geometry" VERBATIM)
add_dependencies(${CMAKE_PROJECT_NAME} nanokey_geometry_check)

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    firmware.c
    settings.c
    settings_store.c
    settings_store_stm32.c
    key_lighting.c
    macro_player.c
    usb_management.c
    protocol/nanokey_protocol.c
    hal.c
    usb/usb_hid.c
    usb/usb_hid_descriptors.c
    usb/usb_hid_stm32_pcd.c
    keyboard_reports.c
    usb_keyboard.c
    nvmem.c
    ledmatrix.c
    led_output.c
    keymap.c
    battery.c


    #BLUETOOTH MODULE
    bt.c
)

# Keep animation math and I2C callbacks small even in a debug firmware build.
# Debug symbols remain available; the rest of the firmware follows the selected build type.
set_source_files_properties(key_lighting.c led_output.c PROPERTIES COMPILE_OPTIONS "-O2")

set_source_files_properties(settings_store.c PROPERTIES COMPILE_DEFINITIONS "NK_STORE_RAM2")
target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE -fstack-usage)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
   Core/Inc
   usb
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)

set(CMAKE_EXPORT_COMPILE_COMMANDS 1)

add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
            $<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/firmware.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
            $<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/firmware.hex
    VERBATIM
)
