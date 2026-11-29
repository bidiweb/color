# Builds google/net_http (a Bazel-only project) as a CMake static library.
#
# net_http ships no CMake build files, so we fetch the source with FetchContent
# and compile the handful of translation units required by the server API into
# `net_http_server`. The source list and link dependencies are derived from the
# Bazel BUILD graph
# (//net_http/server/public:http_server -> evhttp_server -> gzip_zlib,
#  net_logging, shared_files).
#
# Requires a google/net_http revision with server-side RequestInterceptor
# support. Override REST_CHAT_NET_HTTP_REPO / REST_CHAT_NET_HTTP_TAG if building
# against a specific commit or fork.
#
# Callers must have already defined: the Abseil `absl::*` targets, ZLIB::ZLIB,
# PkgConfig::LIBEVENT and Threads::Threads.

include(FetchContent)

set(REST_CHAT_NET_HTTP_REPO "https://github.com/google/net_http.git"
    CACHE STRING "Git repository for google/net_http")
set(REST_CHAT_NET_HTTP_TAG "main"
    CACHE STRING "Git ref (branch, tag, or commit) for google/net_http")

FetchContent_Declare(
  net_http
  GIT_REPOSITORY ${REST_CHAT_NET_HTTP_REPO}
  GIT_TAG        ${REST_CHAT_NET_HTTP_TAG}
)
# net_http has no top-level CMakeLists.txt, so MakeAvailable only populates the
# source tree (no add_subdirectory) and sets ${net_http_SOURCE_DIR}.
FetchContent_MakeAvailable(net_http)

add_library(net_http_server STATIC
  ${net_http_SOURCE_DIR}/net_http/public/header_names.cc
  ${net_http_SOURCE_DIR}/net_http/internal/net_logging.cc
  ${net_http_SOURCE_DIR}/net_http/compression/gzip_zlib.cc
  ${net_http_SOURCE_DIR}/net_http/server/internal/evhttp_request.cc
  ${net_http_SOURCE_DIR}/net_http/server/internal/evhttp_server.cc)

# Includes in the net_http sources are rooted at the repo top, e.g.
# #include "net_http/server/public/httpserver.h".
target_include_directories(net_http_server PUBLIC ${net_http_SOURCE_DIR})

target_link_libraries(net_http_server PUBLIC
  absl::base
  absl::config
  absl::core_headers
  absl::log_severity
  absl::memory
  absl::strings
  absl::synchronization
  absl::span
  absl::time
  ZLIB::ZLIB
  PkgConfig::LIBEVENT
  Threads::Threads)

# Upstream builds at C++14; the sources are forward-compatible and we compile
# them at C++17 to match modern Abseil.
target_compile_features(net_http_server PUBLIC cxx_std_17)
