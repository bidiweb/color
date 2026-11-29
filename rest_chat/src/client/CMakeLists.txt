# Client transport library: libcurl-based, driving the rest_chat client core.
# (The runnable client/demo lives in demo/src.)
add_library(rest_chat_http_client STATIC
  curl_transport.cc
  http_client.cc)
target_include_directories(rest_chat_http_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rest_chat_http_client PUBLIC rest_chat_core rest_chat_wire CURL::libcurl)
