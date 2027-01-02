# Tells CTest which tests take longest, so it starts them first. Included at the end of CMakeLists.txt.
#
# Without it a test of a minute can start last, and the other processors wait for it. CTest remembers the times by
# itself, but only in a build folder that ran all tests before. The numbers are seconds from a Legion Go S
# (December 31, 2026); only their order matters, and a test that is missing here still runs.
foreach(slow_test IN ITEMS
    authored_native_exmem_admission=74 dev_bus_fast=59 authored_native_exmem_admission_stability=58
    authored_python_tests=50 authored_python_tests_sync_review=50
    dev_window_slow_screens=19 authored_native_record_clear_sources=17 title_skin_maker=15 dev_step_operator=15
    dev_wide_geometry=15 build_from_rom_compile=11 authored_post_classification_sources=11 tester_recipe=10)
  string(REPLACE "=" ";" slow_test "${slow_test}")
  list(GET slow_test 0 slow_test_name)
  list(GET slow_test 1 slow_test_seconds)
  if(TEST ${slow_test_name})
    set_tests_properties(${slow_test_name} PROPERTIES COST ${slow_test_seconds})
  endif()
endforeach()
