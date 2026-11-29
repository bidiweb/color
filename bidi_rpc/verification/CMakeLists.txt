# Verification harness: fuzzy driver + simulated lossy network + checker.
add_executable(bidi_rpc_verify src/fuzz_main.cpp)
target_include_directories(bidi_rpc_verify PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(bidi_rpc_verify PRIVATE bidi_rpc_core)

# A fast default run, wired into `ctest`, that fails the build on any violation.
add_test(NAME bidi_rpc_verify_smoke
         COMMAND bidi_rpc_verify --seeds 30 --steps 1500)

# A harsher run: high loss + duplication to stress retransmission and dedup.
add_test(NAME bidi_rpc_verify_lossy
         COMMAND bidi_rpc_verify --seeds 30 --steps 1500 --drop 0.5 --dup 0.3)

# Failover: inject server crashes/restarts (checkpoint + 503/replay recovery).
add_test(NAME bidi_rpc_verify_failover
         COMMAND bidi_rpc_verify --seeds 30 --steps 1500 --failovers 3 --drop 0.4)
