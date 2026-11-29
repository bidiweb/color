# Verification harness: fuzzy driver + simulated lossy network + checker.
add_executable(rest_chat_verify src/fuzz_main.cpp)
target_include_directories(rest_chat_verify PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(rest_chat_verify PRIVATE rest_chat_core)

# A fast default run, wired into `ctest`, that fails the build on any violation.
add_test(NAME rest_chat_verify_smoke
         COMMAND rest_chat_verify --seeds 30 --steps 1500)

# A harsher run: high loss + duplication to stress retransmission and dedup.
add_test(NAME rest_chat_verify_lossy
         COMMAND rest_chat_verify --seeds 30 --steps 1500 --drop 0.5 --dup 0.3)

# Failover: inject server crashes/restarts (checkpoint + 503/replay recovery).
add_test(NAME rest_chat_verify_failover
         COMMAND rest_chat_verify --seeds 30 --steps 1500 --failovers 3 --drop 0.4)
