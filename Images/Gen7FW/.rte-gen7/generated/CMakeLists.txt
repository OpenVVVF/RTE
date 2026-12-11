cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME STM32CubeMX)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM, C and C++ languages
enable_language(C CXX ASM)

# C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Shared InverterProtocol core (single source of truth for the wire format).
# In-tree builds resolve the repo's Lib/ directly; the firmware builder
# passes -DIVP_CORE_DIR=<abs path> when building an emitted tree.
set(IVP_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../Lib/InverterProtocol"
    CACHE PATH "Path to the InverterProtocol library root")
if(NOT IS_DIRECTORY "${IVP_CORE_DIR}/include")
    message(FATAL_ERROR "InverterProtocol core not found at ${IVP_CORE_DIR} "
                        "(pass -DIVP_CORE_DIR=<path>)")
endif()
set(SAFETY_FAULT_LINK_DIR "${IVP_CORE_DIR}/../SafetyFaultLink")
if(NOT IS_DIRECTORY "${SAFETY_FAULT_LINK_DIR}/include")
    message(FATAL_ERROR "SafetyFaultLink core not found at ${SAFETY_FAULT_LINK_DIR}")
endif()

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    ${IVP_CORE_DIR}/src/protocol.c
    ${IVP_CORE_DIR}/src/packet_builder.c
    ${IVP_CORE_DIR}/src/packet_parser.c
    ${IVP_CORE_DIR}/src/trace_protocol.c
    ${SAFETY_FAULT_LINK_DIR}/src/safety_fault_wire.c
    Src/Inverter/InverterMain.cpp
    Src/Inverter/SafetyLink.c
    Src/Inverter/SafetyEcc.c
    Src/Inverter/LoopStats.cpp
    Src/Inverter/platform_api.cpp
    Src/Inverter/Telemetry.cpp
    Src/Inverter/Control/CommandShell.cpp
    Src/Inverter/Control/FaultManager.cpp
    Src/Inverter/Control/CoprocessorFaults.cpp
    Src/Inverter/Control/FaultCallbacks.cpp
    Src/Inverter/Command/CommandManager.cpp
    Src/Inverter/Command/CommandInitializer.cpp
    Src/Inverter/Command/Commands/SystemCommands.cpp
    Src/Inverter/Command/Commands/FaultCommands.cpp
    Src/Inverter/Command/Commands/SensorCommands.cpp
    Src/Inverter/Command/Commands/HelpCommand.cpp
    Src/Inverter/Command/Commands/ControlCommands.cpp
    Src/Inverter/Command/Commands/CalibrationCommands.cpp
    Src/Inverter/Command/Commands/FocCommands.cpp
    Src/Inverter/Command/Commands/CanCommands.cpp
    Src/Inverter/Command/Commands/OpenLoopCommands.cpp
    Src/Inverter/Command/Commands/C2DiagnosticsCommands.cpp
    Src/Inverter/Command/Commands/C2SelfTestCommands.cpp
    Src/Inverter/Command/Commands/TraceCommands.cpp
    Src/Inverter/Command/Commands/I2cCommands.cpp
    Src/Inverter/Control/ControlSupervisor.cpp
    Src/Inverter/Control/OpenLoopController.cpp
    Src/Inverter/Control/FocControlManager.cpp
    Src/Inverter/Control/FocController.cpp
    Src/Inverter/Control/VectorPIController.cpp
    Src/Inverter/Control/VoltageVectorSchedule.cpp
    Src/Inverter/Control/CurrentObserver.cpp
    Src/Inverter/Control/JubileeShe.cpp
    Src/Inverter/Control/MotorParameterEstimator.cpp
    Src/Inverter/Calibration/AutoCalibrationCoordinator.cpp
    Src/Inverter/Calibration/BreakawayCalibrator.cpp
    Src/Inverter/Calibration/CalKvStore.cpp
    Src/Inverter/Calibration/EncoderCycleCalibrator.cpp
    Src/Inverter/Calibration/EncoderLinearityCalibrator.cpp
    Src/Inverter/Calibration/EncoderOffsetCalibrator.cpp
    Src/Inverter/Calibration/FluxLinkageCalibrator.cpp
    Src/Inverter/Calibration/InductanceCalibrator.cpp
    Src/Inverter/Calibration/InductionMotorCalibrator.cpp
    Src/Inverter/Calibration/InductionVHzCalibrator.cpp
    Src/Inverter/Calibration/MotorCalibration.cpp
    Src/Inverter/Calibration/PoleCalibrator.cpp
    Src/Inverter/Calibration/ResistanceCalibrator.cpp
    Src/Inverter/Calibration/Common/BreakawayFinder.cpp
    Src/Inverter/Calibration/Common/CalibrationHardware.cpp
    Src/Inverter/Calibration/Common/CalScratchBuffer.cpp
    Src/Inverter/Calibration/Common/CurrentLimitedRamp.cpp
    Src/Inverter/Calibration/Common/EncoderTracker.cpp
    Src/Inverter/Drivers/Storage/RteParamStore.cpp
    Src/Inverter/Drivers/Storage/MotorConfigStore.cpp
    Src/Inverter/Drivers/GateDriver/gate_driver.c
    Src/Inverter/Drivers/CAN/can_display.c
    Src/Inverter/Drivers/CAN/FdcanFault.cpp
    Src/Inverter/Drivers/UART/mcp2221a_driver.c
    Src/Inverter/Drivers/Storage/cy15b102q_driver.c
    Src/Inverter/Drivers/Storage/FramStore.cpp
    Src/Inverter/Drivers/Logging/ontime_logger.c
    Src/Inverter/Drivers/Logging/SupplyMonitor.cpp
    Src/Inverter/Drivers/Logging/TraceRecorder.cpp
    Src/Inverter/Drivers/PWM/pwm.cpp
    Src/Inverter/Drivers/Sensors/CurrentSensor.cpp
    Src/Inverter/Drivers/Sensors/CurrentSensorTest.cpp
    Src/Inverter/Drivers/Sensors/DcLinkCurrentSensor.cpp
    Src/Inverter/Drivers/Sensors/DcLinkVoltageSensor.cpp
    Src/Inverter/Drivers/Sensors/EncoderADC.cpp
    Src/Inverter/Drivers/Sensors/PhaseCurrentADC.cpp
    Src/Inverter/Drivers/Sensors/PoleEstimator.cpp
    Src/Inverter/Drivers/Sensors/MAX22530.cpp
    Src/Inverter/Drivers/Sensors/ApplicationSensors.cpp
    Src/Inverter/Drivers/Sensors/SpikeRecorder.cpp
    Src/Inverter/Drivers/Sensors/SampleScheduler.cpp
    Src/Inverter/Drivers/I2C/HalI2cBus.cpp
    Src/Inverter/Drivers/I2C/OnboardTempSensor.cpp
    Src/Inverter/Drivers/I2C/RailMonitor.cpp
    Src/Inverter/Drivers/I2C/I2cSensors.cpp
    Src/Inverter/Drivers/CAN/CanBus.cpp
    Src/Inverter/Drivers/CAN/CanProtocolTransport.cpp
    Src/Inverter/Drivers/CAN/CanSession.cpp
)

# Add RTE-generated domain sources if they exist. These are produced by
# RTECodeEmitter and live in <firmware-root>/generated/.
file(GLOB GENERATED_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/generated/*_generated.cpp
)
if(GENERATED_SOURCES)
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${GENERATED_SOURCES})
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/generated
    )
endif()

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    ${SAFETY_FAULT_LINK_DIR}/include
    ${IVP_CORE_DIR}/include
    Inc/Inverter
    Inc/Inverter/Control
    Inc/Inverter/Control/Math
    Inc/Inverter/Calibration
    Inc/Inverter/Calibration/Common
    Inc/Inverter/Command
    Inc/Inverter/Drivers/GateDriver
    Inc/Inverter/Drivers/CAN
    Inc/Inverter/Drivers/UART
    Inc/Inverter/Drivers/Storage
    Inc/Inverter/Drivers/Logging
    Inc/Inverter/Drivers/PWM
    Inc/Inverter/Drivers/Sensors
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    HSE_VALUE=8000000U
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)

# newlib-nano disables float formatting by default; pull in the float-aware
# printf implementation so Telemetry::printf("%.3f", ...) works.
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE -u _printf_float)

# Emit a linker map so memory-analysis tooling can attribute DTCMRAM/RAM_Dx
# usage to individual symbols and object files.
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.map
)

# Generate a raw binary after linking so the .bin is always in sync with the .elf.
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.bin
    COMMENT "Generating ${CMAKE_PROJECT_NAME}.bin"
)

# ---------------------------------------------------------------------------
# DTCMRAM usage analysis
# ---------------------------------------------------------------------------
# Locate analyze_memory.py.  In-tree IVP_CORE_DIR points at the repo's
# Lib/InverterProtocol, so ../../Tools/analyze_memory.py from that directory is
# correct. The source-tree fallback is three levels above MainProcessor. Emitted
# builds receive an absolute IVP_CORE_DIR from RTEFirmwareBuilder and the same
# relative derivation still reaches the repo root.
set(RTE_MEMORY_ANALYZER "" CACHE FILEPATH "Path to Tools/analyze_memory.py")
if(NOT RTE_MEMORY_ANALYZER)
    if(DEFINED IVP_CORE_DIR)
        set(_derived_analyzer "${IVP_CORE_DIR}/../../Tools/analyze_memory.py")
        if(EXISTS "${_derived_analyzer}")
            set(RTE_MEMORY_ANALYZER "${_derived_analyzer}")
        endif()
    endif()
    if(NOT RTE_MEMORY_ANALYZER)
        set(_default_analyzer "${CMAKE_CURRENT_SOURCE_DIR}/../../../Tools/analyze_memory.py")
        if(EXISTS "${_default_analyzer}")
            set(RTE_MEMORY_ANALYZER "${_default_analyzer}")
        endif()
    endif()
endif()

set(RTE_DTCM_BUDGET "118000" CACHE STRING "DTCMRAM budget in bytes (default leaves 10 KB headroom)")

if(RTE_MEMORY_ANALYZER AND EXISTS "${RTE_MEMORY_ANALYZER}")
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND python3 "${RTE_MEMORY_ANALYZER}"
                "$<TARGET_FILE:${CMAKE_PROJECT_NAME}>"
                --map "${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.map"
                --budget-dtcm ${RTE_DTCM_BUDGET}
        COMMENT "Analyzing DTCMRAM usage"
    )
else()
    message(STATUS "DTCMRAM analyzer not found; skipping memory-budget check.")
endif()
