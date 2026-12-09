cmake_minimum_required(VERSION 3.22)
project(F28379D LANGUAGES C CXX ASM)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(C2000WARE_ROOT "$ENV{C2000WARE}" CACHE PATH "Path to TI C2000Ware")
if(NOT IS_DIRECTORY "${C2000WARE_ROOT}/driverlib/f2837xd/driverlib")
    message(FATAL_ERROR "C2000Ware was not found. Set C2000WARE or -DC2000WARE_ROOT=<path>.")
endif()

set(IVP_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../Lib/InverterProtocol"
    CACHE PATH "Path to the InverterProtocol library root")
if(NOT EXISTS "${IVP_CORE_DIR}/include/inverter_protocol/c2000_wire.h")
    message(FATAL_ERROR "InverterProtocol C2000 wire adapter not found at ${IVP_CORE_DIR}")
endif()

get_filename_component(RTE_C2000_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
get_filename_component(RTE_C2000_ROOT "${RTE_C2000_BIN}" DIRECTORY)
set(C2000_DEVICE_DIR "${C2000WARE_ROOT}/device_support/f2837xd")
set(C2000_DRIVERLIB_DIR "${C2000WARE_ROOT}/driverlib/f2837xd/driverlib")
set(C2000_LINKER_TEMPLATE "${C2000_DEVICE_DIR}/common/cmd/2837xD_FLASH_lnk_cpu1.cmd")
set(C2000_LINKER_CMD "${CMAKE_CURRENT_BINARY_DIR}/rte_f28379d_flash.cmd")
file(READ "${C2000_LINKER_TEMPLATE}" C2000_LINKER_CONTENTS)
string(REPLACE "   .stack              : > RAMM1       PAGE = 1"
               "   .stack              : > RAMGS0      PAGE = 1"
               C2000_LINKER_CONTENTS "${C2000_LINKER_CONTENTS}")
string(REPLACE "   .bss                : > RAMLS5,       PAGE = 1"
               "   .bss                : >> RAMLS5 | RAMGS1 | RAMGS2 | RAMGS3 | RAMGS4, PAGE = 1"
               C2000_LINKER_CONTENTS "${C2000_LINKER_CONTENTS}")
string(REPLACE "   .cinit              : > FLASHB      PAGE = 0, ALIGN(8)"
               "   .cinit              : >> FLASHB | FLASHC | FLASHD | FLASHE PAGE = 0, ALIGN(8)"
               C2000_LINKER_CONTENTS "${C2000_LINKER_CONTENTS}")
string(REPLACE "   .init_array         : > FLASHB,       PAGE = 0,       ALIGN(8)"
               "   .init_array         : >> FLASHB | FLASHC | FLASHD | FLASHE, PAGE = 0, ALIGN(8)"
               C2000_LINKER_CONTENTS "${C2000_LINKER_CONTENTS}")
file(WRITE "${C2000_LINKER_CMD}" "${C2000_LINKER_CONTENTS}")
set(C2000_DRIVERLIB_LIB "${C2000_DRIVERLIB_DIR}/ccs/Release/driverlib.lib")
if(NOT EXISTS "${C2000_DRIVERLIB_LIB}")
    message(FATAL_ERROR "F2837xD driverlib.lib not found at ${C2000_DRIVERLIB_LIB}")
endif()

file(GLOB GENERATED_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_generated.cpp")

add_executable(F28379D
    src/main.cpp
    src/board.cpp
    src/platform_api.cpp
    src/external_mode.cpp
    src/telemetry.cpp
    "${IVP_CORE_DIR}/src/c2000_wire.c"
    "${C2000_DEVICE_DIR}/common/source/device.c"
    "${C2000_DEVICE_DIR}/common/source/F2837xD_CodeStartBranch.asm"
    ${GENERATED_SOURCES}
)

target_include_directories(F28379D PRIVATE
    include
    generated
    "${IVP_CORE_DIR}/include"
    "${RTE_C2000_ROOT}/include"
    "${C2000_DEVICE_DIR}/common/include"
    "${C2000_DRIVERLIB_DIR}"
)

target_compile_definitions(F28379D PRIVATE CPU1 _LAUNCHXL_F28379D _FLASH)
target_link_directories(F28379D PRIVATE "${RTE_C2000_ROOT}/lib")
target_link_options(F28379D PRIVATE
    -z
    --entry_point=code_start
    --stack_size=0x800
    --heap_size=0x100
    --reread_libs
    --rom_model
    "-m${CMAKE_CURRENT_BINARY_DIR}/F28379D.map"
)
target_link_libraries(F28379D PRIVATE
    "${C2000_LINKER_CMD}"
    "${C2000_DRIVERLIB_LIB}"
    "${RTE_C2000_ROOT}/lib/libc.a"
)

add_custom_command(TARGET F28379D POST_BUILD
    COMMAND "${RTE_C2000_ROOT}/bin/hex2000" --binary
            -o "${CMAKE_CURRENT_BINARY_DIR}/F28379D.bin" $<TARGET_FILE:F28379D>
    COMMENT "Generating F28379D.bin"
)
