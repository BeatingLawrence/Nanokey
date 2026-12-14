if(NOT DEFINED INPUT OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "INPUT and OUTPUT are required")
endif()
get_filename_component(output_dir "${OUTPUT}" DIRECTORY)
set(iconset "${output_dir}/nanokey.iconset")
file(MAKE_DIRECTORY "${iconset}")
foreach(size 16 32 128 256 512)
    execute_process(COMMAND /usr/bin/sips -z ${size} ${size} "${INPUT}"
        --out "${iconset}/icon_${size}x${size}.png"
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    math(EXPR retina "${size} * 2")
    execute_process(COMMAND /usr/bin/sips -z ${retina} ${retina} "${INPUT}"
        --out "${iconset}/icon_${size}x${size}@2x.png"
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endforeach()
execute_process(COMMAND /usr/bin/iconutil -c icns "${iconset}" -o "${OUTPUT}"
    COMMAND_ERROR_IS_FATAL ANY)
