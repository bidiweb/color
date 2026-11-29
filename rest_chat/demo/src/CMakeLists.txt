# Demo executables: the runnable rest_chat client and server.
#
# Each is built only when its transport library was configured (libcurl for the
# client; libevent/net_http for the server), so the demo follows whatever the
# top-level build enabled.

if(TARGET rest_chat_http_client)
  add_executable(rest_chat_client client_main.cc)
  target_link_libraries(rest_chat_client PRIVATE rest_chat_http_client)
else()
  message(STATUS "rest_chat_http_client not built; skipping rest_chat_client demo.")
endif()

if(TARGET rest_chat_interceptor)
  add_executable(rest_chat_server server_main.cc)
  target_link_libraries(rest_chat_server PRIVATE rest_chat_interceptor)
else()
  message(STATUS "rest_chat_interceptor not built; skipping rest_chat_server demo.")
endif()
