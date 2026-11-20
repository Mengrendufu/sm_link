cmake_minimum_required(VERSION 3.16)
project(sm_link VERSION 0.1.0 LANGUAGES C)

if(TARGET sm_hsm)
    set(sm_link_hsm_target sm_hsm)
else()
    set(SM_LINK_HSM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sm_hsm"
        CACHE PATH "Path to sm_hsm when no sm_hsm target is provided")
    add_library(sm_link_hsm STATIC "${SM_LINK_HSM_DIR}/src/sm_hsm.c")
    target_include_directories(sm_link_hsm PUBLIC
        "${SM_LINK_HSM_DIR}/include"
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ports")
    target_compile_features(sm_link_hsm PUBLIC c_std_99)
    set_target_properties(sm_link_hsm PROPERTIES C_EXTENSIONS OFF)
    set(sm_link_hsm_target sm_link_hsm)
endif()

add_library(sm_link STATIC
    src/sm_linker.c
    src/sm_link_pending.c
    src/sm_link_defer.c)
target_include_directories(sm_link PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ports)
option(SM_LINK_BUILD_EXAMPLES "Build the Win32 HDLC loopback example" OFF)
set(SM_LINK_AO_EVT_HEADER "" CACHE FILEPATH "Owning AO's public EVT header")
if(SM_LINK_BUILD_EXAMPLES)
    if(NOT WIN32 OR TARGET sm_sst OR SM_LINK_SST_PORT_DIR)
        message(FATAL_ERROR "The example requires the bundled Win32 SST port")
    endif()
    if(SM_LINK_AO_EVT_HEADER)
        message(FATAL_ERROR "The example supplies its own EVT header; leave it unset")
    endif()
    set(SM_LINK_AO_EVT_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/examples/loopback_evt.h")
endif()
if(NOT SM_LINK_AO_EVT_HEADER)
    message(FATAL_ERROR "Set SM_LINK_AO_EVT_HEADER")
endif()
target_compile_definitions(sm_link PRIVATE
    "SM_LINK_AO_EVT_HEADER=\"${SM_LINK_AO_EVT_HEADER}\"")
if(TARGET sm_sst)
    target_link_libraries(sm_link PUBLIC sm_sst)
else()
    set(SM_LINK_SST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sm_sst"
        CACHE PATH "Path to the sm_sst headers")
    set(SM_LINK_SST_PORT_DIR "" CACHE PATH "Directory containing the consumer's sst_port.h")
    if(WIN32 AND NOT SM_LINK_SST_PORT_DIR)
        set(SM_LINK_SST_PORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ports")
        target_sources(sm_link PRIVATE
            "${SM_LINK_SST_DIR}/sst_c/src/sst.c"
            ports/sst_port.c)
    elseif(NOT EXISTS "${SM_LINK_SST_PORT_DIR}/sst_port.h")
        message(FATAL_ERROR "Set SM_LINK_SST_PORT_DIR to your SST port or provide an sm_sst target")
    endif()
    target_include_directories(sm_link PUBLIC
        "${SM_LINK_SST_DIR}/include" "${SM_LINK_SST_PORT_DIR}")
endif()
target_link_libraries(sm_link PUBLIC ${sm_link_hsm_target})
target_compile_features(sm_link PUBLIC c_std_99)
set_target_properties(sm_link PROPERTIES C_EXTENSIONS OFF)

if(SM_LINK_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# Historical tests are retained but not built or registered.
