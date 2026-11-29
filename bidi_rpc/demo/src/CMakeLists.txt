# Demo executables: the runnable bidi_rpc client and server.
#
# Each is built only when its transport library was configured (libcurl for the
# client; libevent/net_http for the server), so the demo follows whatever the
# top-level build enabled.

if(TARGET bidi_rpc_http_client)
  add_executable(bidi_rpc_client bidi_rpc_client_main.cc)
  target_link_libraries(bidi_rpc_client PRIVATE bidi_rpc_http_client)
else()
  message(STATUS "bidi_rpc_http_client not built; skipping bidi_rpc_client demo.")
endif()

if(TARGET bidi_rpc_interceptor)
  add_executable(bidi_rpc_server bidi_rpc_server_main.cc)
  target_link_libraries(bidi_rpc_server PRIVATE bidi_rpc_interceptor)
else()
  message(STATUS "bidi_rpc_interceptor not built; skipping bidi_rpc_server demo.")
endif()
