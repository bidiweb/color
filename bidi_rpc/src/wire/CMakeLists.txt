# JSON serialization for the failover checkpoint file and replay body.
# Shared by the client and server transports.
add_library(bidi_rpc_wire STATIC failover_json.cc)
target_include_directories(bidi_rpc_wire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bidi_rpc_wire PUBLIC bidi_rpc_core)
