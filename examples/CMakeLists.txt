if(NOT TARGET sm_hdlc_encoder AND NOT TARGET sm_hdlc_decoder)
    set(SM_LINK_HDLC_DIR "${PROJECT_SOURCE_DIR}/../sm_hdlc"
        CACHE PATH "Path to the existing sm_hdlc library")
    add_subdirectory("${SM_LINK_HDLC_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/sm_hdlc")
elseif(NOT TARGET sm_hdlc_encoder OR NOT TARGET sm_hdlc_decoder)
    message(FATAL_ERROR "Provide both sm_hdlc_encoder and sm_hdlc_decoder targets")
endif()

add_executable(sm_link_loopback loopback.c protocol_template.c sm_link_hdlc.c)
target_compile_definitions(sm_link_loopback PRIVATE
    "SM_LINK_AO_EVT_HEADER=\"loopback_evt.h\"")
target_link_libraries(sm_link_loopback PRIVATE sm_link sm_hdlc_encoder sm_hdlc_decoder)
set_target_properties(sm_link_loopback PROPERTIES C_EXTENSIONS OFF)

add_executable(sm_link_ordering ordering_test.c protocol_template.c)
target_compile_definitions(sm_link_ordering PRIVATE
    "SM_LINK_AO_EVT_HEADER=\"loopback_evt.h\"")
target_link_libraries(sm_link_ordering PRIVATE sm_link)
set_target_properties(sm_link_ordering PROPERTIES C_EXTENSIONS OFF)
