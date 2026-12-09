cmake_minimum_required(VERSION 3.22)
project(Ti6PhFW LANGUAGES C CXX ASM)

set(C2000WARE_ROOT "" CACHE PATH "C2000Ware core SDK root")
set(C2000_CGT_ROOT "" CACHE PATH "TI C2000 code generation tools root")
if(NOT EXISTS "${C2000WARE_ROOT}/driverlib/f2837xd/driverlib/epwm.h")
    message(FATAL_ERROR "C2000WARE_ROOT must point to the C2000Ware core SDK")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 98)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_FLAGS_RELEASE "--opt_level=4 --opt_for_speed=5 --define=NDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "--opt_level=4 --opt_for_speed=5 --define=NDEBUG")
set(CMAKE_C_FLAGS_DEBUG "--opt_level=0 -g")
set(CMAKE_CXX_FLAGS_DEBUG "--opt_level=0 -g")

set(DRIVERLIB "${C2000WARE_ROOT}/driverlib/f2837xd/driverlib")
set(DEVICE_SUPPORT "${C2000WARE_ROOT}/device_support/f2837xd")
file(GLOB GENERATED_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_generated.cpp")

add_executable(Ti6PhFW
    Src/main.cpp
    Src/board.cpp
    Src/platform_api.cpp
    ${GENERATED_SOURCES}
    ${DRIVERLIB}/adc.c
    ${DRIVERLIB}/dac.c
    ${DRIVERLIB}/epwm.c
    ${DRIVERLIB}/flash.c
    ${DRIVERLIB}/gpio.c
    ${DRIVERLIB}/interrupt.c
    ${DRIVERLIB}/sysctl.c
    ${DEVICE_SUPPORT}/common/source/device.c
    ${DEVICE_SUPPORT}/common/source/F2837xD_CodeStartBranch.asm
    ${DEVICE_SUPPORT}/common/source/F2837xD_usDelay.asm
)

set_target_properties(Ti6PhFW PROPERTIES SUFFIX ".out")

target_compile_definitions(Ti6PhFW PRIVATE
    CPU1
    _FLASH
    RTE_C2000_CPP03=1
)

target_include_directories(Ti6PhFW PRIVATE
    Inc
    generated
    ${C2000_CGT_ROOT}/include
    ${DRIVERLIB}
    ${DEVICE_SUPPORT}/common/include
    ${DEVICE_SUPPORT}/headers/include
)

target_link_options(Ti6PhFW PRIVATE
    --rom_model
    --heap_size=0x400
    --stack_size=0x300
    "--search_path=${C2000_CGT_ROOT}/lib"
    --library=rts2800_fpu32_eabi.lib
    "${DEVICE_SUPPORT}/headers/cmd/F2837xD_Headers_nonBIOS_cpu1.cmd"
    "${DEVICE_SUPPORT}/common/cmd/2837xD_FLASH_lnk_cpu1.cmd"
)

add_custom_command(TARGET Ti6PhFW POST_BUILD
    COMMAND "${C2000_CGT_ROOT}/bin/hex2000"
        --binary --outfile=Ti6PhFW.bin Ti6PhFW.out
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMENT "Generating Ti6PhFW.bin"
)
