# JSON serialization for the failover checkpoint file and replay body.
# Shared by the client and server transports.
add_library(rest_chat_wire STATIC failover_json.cc)
target_include_directories(rest_chat_wire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rest_chat_wire PUBLIC rest_chat_core)
