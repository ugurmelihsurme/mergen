set(LIBFIND_DEBUG "TRUE")
#if (LIBFIND_DEBUG)
#  message(STATUS "Running right..for true")
#  else()
#  message(STATUS "Running right.. for false")
#endif()

add_subdirectory(malutil)
add_subdirectory(malattributes)
add_subdirectory(mal)
add_subdirectory(malbinary)
add_subdirectory(malsplitbinary)

# MO_BUILD_TESTS is declared at the top level (CMakeLists.txt); default ON here
# keeps standalone library builds testing as well.
option(MO_BUILD_TESTS "Build CCSDS MO test applications" ON)
if(MO_BUILD_TESTS)
  add_subdirectory(test/encoding)
endif()
