# Peer-service example: one build tree produces one board image.
#   cmake -B build-local  -DSM_LINK_BUILD_EXAMPLES=ON -DSVC_PRESET=local
#   cmake -B build-remote -DSM_LINK_BUILD_EXAMPLES=ON -DSVC_PRESET=remote
set(SVC_PRESET "local" CACHE STRING "Board preset: local or remote")
if(NOT SVC_PRESET MATCHES "^(local|remote)$")
    message(FATAL_ERROR "SVC_PRESET must be local or remote")
endif()

set(SM_LINK_HDLC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../sm_hdlc"
    CACHE PATH "Path to sm_hdlc")
set(SVC_COMMON_C_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../common_c"
    CACHE PATH "Path to common_c")
add_subdirectory("${SM_LINK_HDLC_DIR}" "${CMAKE_BINARY_DIR}/sm_hdlc")

# Pooled events change SST_Evt's layout; the definition must be public
# so the library and every consumer compile the same struct.
target_compile_definitions(sm_link PUBLIC SST_EVT_POOL_NUM=1)

set(SVC_EXAMPLE_INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}/aos/service
    ${CMAKE_CURRENT_SOURCE_DIR}/aos/sm_link
    ${CMAKE_CURRENT_SOURCE_DIR}/proto
    ${CMAKE_CURRENT_SOURCE_DIR}/bsp
    ${CMAKE_CURRENT_SOURCE_DIR}/bsp/config/${SVC_PRESET}
    ${SVC_COMMON_C_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../ports)

# sm_linker.h needs bsp.h; the pooled ports/sst_evt_pool.c needs
# common_c's static_pool on the path.
target_include_directories(sm_link PRIVATE ${SVC_EXAMPLE_INCLUDES})

add_executable(Service
    main.c
    bsp/bsp.c
    aos/sm_link/svc_link.c
    aos/service/svc_service.c
    proto/svc_carrier.c
    proto/svc_msg.c
    ${SVC_COMMON_C_DIR}/src/static_pool/static_pool.c)
target_include_directories(Service PRIVATE ${SVC_EXAMPLE_INCLUDES})
target_link_libraries(Service PRIVATE
    sm_link sm_hdlc_encoder sm_hdlc_decoder)
target_compile_features(Service PRIVATE c_std_99)
set_target_properties(Service PROPERTIES C_EXTENSIONS OFF)
