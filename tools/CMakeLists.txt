# Operator tools (B-041+). Deliberately transport-independent: they link
# mo_dds only, so a router policy can be inspected on a build with every
# transport OFF — which is exactly how a closed-network deployment is checked
# before any traffic exists.
add_executable(mo_router_probe mo_router_probe.c)
target_link_libraries(mo_router_probe PRIVATE mo_dds)
