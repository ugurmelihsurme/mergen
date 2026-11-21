# CCSDS MAL Binary / Split-Binary roundtrip test (B-002, see ../../../BACKLOG.md)
add_executable(testencoding
    src/encoding.c
    src/main.c
)

target_include_directories(testencoding PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(testencoding PRIVATE
    malsplitbinary
    malbinary
    mal
    malattributes
    malutil
)

enable_testing()
add_test(NAME malbinary_roundtrip COMMAND testencoding)