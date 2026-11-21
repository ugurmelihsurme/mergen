# CTest customization copied to the top of the build tree (see top-level CMakeLists).
set(CTEST_CUSTOM_TESTS_IGNORE
    czmq_selftest   # binary lives in an EXCLUDE_FROM_ALL vendor dir; never built here
)