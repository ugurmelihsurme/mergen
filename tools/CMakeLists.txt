# Operator tools (B-041+). Deliberately transport-independent: they link
# mo_dds only, so a router policy can be inspected on a build with every
# transport OFF — which is exactly how a closed-network deployment is checked
# before any traffic exists.
add_executable(mo_router_probe mo_router_probe.c)
target_link_libraries(mo_router_probe PRIVATE mo_dds)

# B-043 threshold calibration: the size-sweep latency bench. Same
# transport-independent discipline — it builds everywhere and skips at
# runtime whatever backend is not compiled in (the measured pair is
# cyclone/fastdds; see the tool header for why ZMQ is absent).
add_executable(mo_bench mo_bench.c)
target_link_libraries(mo_bench PRIVATE mo_dds)

# B-061 packaging (REQ-DEPLOY-01): operator tools ship in the deploy tree's
# bin/ — they are how a closed-network deployment is checked before traffic.
install(TARGETS mo_router_probe mo_bench RUNTIME DESTINATION bin)
