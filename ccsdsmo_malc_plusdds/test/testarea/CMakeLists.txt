# Generated CCSDS "testarea" test types (genmal output, MIT/CNES).
# Built as a plain static lib for the demo (B-013) — no install/export yet.
file(GLOB TESTAREA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

add_library(testarea STATIC ${TESTAREA_SOURCES})

target_include_directories(testarea PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(testarea PUBLIC mal malbinary malsplitbinary)