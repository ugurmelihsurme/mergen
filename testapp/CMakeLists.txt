add_executable(bar bar.cpp)

#target_link_libraries(bar PRIVATE Foo::foo)

# NOTE: the upstream `install(TARGETS bar RUNTIME DESTINATION bin)` rule that
# used to live here was removed by B-061 — `bar` is a CNES example, not part
# of the deploy package (DEPLOY.md: bin/ carries OUR demos + operator tools).
# The packaging install surface is defined in the top-level CMakeLists and
# tools/ + demo/ only.
