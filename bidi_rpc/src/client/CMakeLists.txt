# Client transport library: libcurl-based, driving the bidi_rpc client core.
# (The runnable client/demo lives in demo/src.)
add_library(bidi_rpc_http_client STATIC
  curl_transport.cc
  bidi_rpc_http_client.cc)
target_include_directories(bidi_rpc_http_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bidi_rpc_http_client PUBLIC bidi_rpc_core bidi_rpc_wire CURL::libcurl)
