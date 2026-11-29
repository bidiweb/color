# Server library: bidi_rpc as a net_http request interceptor.
# (The runnable server/demo lives in demo/src.)
#
# net_http_server (built by cmake/BuildNetHttp.cmake) publicly carries its
# include directory and the Abseil / libevent / zlib / pthreads dependencies.
add_library(bidi_rpc_interceptor STATIC bidi_rpc_interceptor.cc)
target_include_directories(bidi_rpc_interceptor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bidi_rpc_interceptor PUBLIC bidi_rpc_core bidi_rpc_wire net_http_server)
