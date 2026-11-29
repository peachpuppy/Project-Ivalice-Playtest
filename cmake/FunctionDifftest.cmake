# Function-level differential tests (docs/DESIGN_FUNCTION_DIFFERENTIAL_TESTS_01.md).
# Only the project-authored reference interpreter self-test is registered here;
# it needs no translator checkout, generated bank or private input.
if(BUILD_TESTING)
  add_executable(armref_selftest tests/armref_selftest.c tools/difftest/armref.c)
  target_include_directories(armref_selftest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tools/difftest")
  ivalice_warnings(armref_selftest)
  add_test(NAME armref_selftest COMMAND armref_selftest)
endif()
