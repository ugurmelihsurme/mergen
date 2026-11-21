# No-op shadow module (see top-level CMakeLists CMAKE_MODULE_PATH).
# libzmq 4.3.5 and czmq 4.2.0 each add a global custom target named
# "clang-format"/"clang-format-check"/"clang-format-fix"; two of them in one
# superbuild collide (CMP0002). These convenience targets are irrelevant for
# vendored sources, so both includes resolve to this empty module instead.