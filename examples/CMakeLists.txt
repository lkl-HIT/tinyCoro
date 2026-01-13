file(GLOB SOURCES "*.cpp")

set(debug_name coro_debug)

# Protobuf generation for RPC
protobuf_generate_cpp(RPC_PROTO_SRCS RPC_PROTO_HDRS ${PROJECT_SOURCE_DIR}/include/coro/rpc/rpc_meta.proto)
add_library(rpc_proto ${RPC_PROTO_SRCS} ${RPC_PROTO_HDRS})
target_link_libraries(rpc_proto PUBLIC protobuf::libprotobuf)
target_include_directories(rpc_proto PUBLIC ${CMAKE_CURRENT_BINARY_DIR})

# auto build new examples
foreach(SOURCE ${SOURCES})
    get_filename_component(FILENAME "${SOURCE}" NAME)
    get_filename_component(TARNAME "${SOURCE}" NAME_WE)
    add_executable(${TARNAME} ${FILENAME})
    target_link_libraries(${TARNAME} ${PROJECT_NAME} rpc_proto)
    target_compile_definitions(${TARNAME} PRIVATE "$<$<CONFIG:DEBUG>:DEBUG>")
    target_compile_definitions(${TARNAME} PRIVATE "$<$<CONFIG:RELEASE>:RELEASE>")

    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
      target_compile_options(${TARNAME} PRIVATE "-g")
    endif()
    if(ENABLE_COMPILE_OPTIMIZE)
      target_compile_options(${TARNAME} PUBLIC -O3)
    endif()
endforeach()

if(TARGET ${debug_name})
    add_custom_target(build-debug
        COMMAND echo "build ${debug_name}..."
        DEPENDS ${debug_name}
    )
    add_custom_target(run-debug
        COMMAND $<TARGET_FILE:${debug_name}>
        DEPENDS ${debug_name}
    )
endif()
