cmake_minimum_required(VERSION 3.16)
project(sm_link_app VERSION 0.1.0 LANGUAGES C)

# The kernel and the wire codec are pinned as submodules under 3rd_party/.
set(SM_LINK_SST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/3rd_party/sst"
    CACHE PATH "Path to the sm_sst kernel")
set(SM_LINK_HDLC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/3rd_party/hdlc"
    CACHE PATH "Path to sm_hdlc")
set(SVC_PRESET "local" CACHE STRING "Endpoint identity: local or remote")
if(NOT SVC_PRESET MATCHES "^(local|remote)$")
    message(FATAL_ERROR "SVC_PRESET must be local or remote")
endif()

set(SST_HSM_DIR "${SM_LINK_SST_DIR}/3rd_party/sm_hsm")

# ---- SST kernel: the core units plus the POSIX port ---------------------
add_library(sst STATIC
    "${SM_LINK_SST_DIR}/src/sst_defer.c"
    "${SM_LINK_SST_DIR}/src/sst_equeue.c"
    "${SM_LINK_SST_DIR}/src/sst_evt.c"
    "${SM_LINK_SST_DIR}/src/sst_evt_attrs.c"
    "${SM_LINK_SST_DIR}/src/sst_kernel.c"
    "${SM_LINK_SST_DIR}/src/sst_mpool.c"
    "${SM_LINK_SST_DIR}/src/sst_pubsub.c"
    "${SM_LINK_SST_DIR}/src/sst_pubsub_attrs.c"
    "${SM_LINK_SST_DIR}/src/sst_task.c"
    "${SM_LINK_SST_DIR}/src/sst_task_attrs.c"
    "${SM_LINK_SST_DIR}/src/sst_time_evt.c"
    "${SM_LINK_SST_DIR}/src/sst_time_evt_attrs.c"
    "${SM_LINK_SST_DIR}/ports/posix/sst_port.c")
target_include_directories(sst PUBLIC
    "${SM_LINK_SST_DIR}/include"
    "${SM_LINK_SST_DIR}/ports/posix"
    "${CMAKE_CURRENT_SOURCE_DIR}/application")
target_compile_definitions(sst PUBLIC _POSIX_C_SOURCE=200809L)
target_compile_features(sst PUBLIC c_std_99)
find_package(Threads REQUIRED)
target_link_libraries(sst PUBLIC Threads::Threads)

# ---- sm_hsm: hierarchy core; its consumer port is ports/sm_port.h ------
add_library(sm_hsm STATIC "${SST_HSM_DIR}/src/sm_hsm.c")
target_include_directories(sm_hsm
    PUBLIC "${SST_HSM_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ports")
target_compile_features(sm_hsm PUBLIC c_std_99)

# ---- sm_link: the passive Linker HSM, one peer-independent unit ---------
add_library(sm_link STATIC
    sm_link/sm_linker.c
    sm_link/sm_link_pending.c
    sm_link/sm_link_defer.c)
target_include_directories(sm_link PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/sm_link"
    "${CMAKE_CURRENT_SOURCE_DIR}/ports")
target_link_libraries(sm_link PUBLIC sst sm_hsm)
target_compile_features(sm_link PUBLIC c_std_99)
target_compile_options(sm_link PRIVATE -O2 -Wall -Wextra)

# ---- HDLC framing, used by the UDP carrier ------------------------------
add_subdirectory("${SM_LINK_HDLC_DIR}" "${CMAKE_BINARY_DIR}/sm_hdlc")

# ---- the peer application ----------------------------------------------
# Sources, includes and flags mirror scripts/build.sh; the preset selects
# bsp/config/<preset> for the endpoint identity and cadence seed.
add_executable(service
    application/main.c
    application/comm_broker.c
    application/comm_msg.c
    application/udp_test_link/udp_link.c
    bsp/bsp.c)
target_include_directories(service PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/application"
    "${CMAKE_CURRENT_SOURCE_DIR}/application/udp_test_link"
    "${CMAKE_CURRENT_SOURCE_DIR}/ports"
    "${CMAKE_CURRENT_SOURCE_DIR}/bsp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bsp/config/${SVC_PRESET}")
target_link_libraries(service PRIVATE
    sm_link sm_hdlc_encoder sm_hdlc_decoder)
target_compile_features(service PRIVATE c_std_99)
target_compile_options(service PRIVATE -O2 -Wall -Wextra)

foreach(target IN ITEMS sst sm_hsm sm_link service)
    set_target_properties(${target} PROPERTIES C_EXTENSIONS OFF)
endforeach()
