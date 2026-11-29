# Server library: rest_chat as a net_http request interceptor.
# (The runnable server/demo lives in demo/src.)
#
# net_http_server (built by cmake/BuildNetHttp.cmake) publicly carries its
# include directory and the Abseil / libevent / zlib / pthreads dependencies.
add_library(rest_chat_interceptor STATIC interceptor.cc)
target_include_directories(rest_chat_interceptor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rest_chat_interceptor PUBLIC rest_chat_core rest_chat_wire net_http_server)
