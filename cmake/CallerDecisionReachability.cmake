# Focused source-invariant and lower-level component coverage. No old matrix.
add_executable(authored_caller_decision_reachability_test tests/caller_decision_reachability_test.c
  $<TARGET_OBJECTS:return_cpu0_bank> $<TARGET_OBJECTS:return_cpu1_bank>
  $<TARGET_OBJECTS:return_lower_bank> $<TARGET_OBJECTS:caller_decision_cpu0_bank>)
target_include_directories(authored_caller_decision_reachability_test PRIVATE
  "${ivalice_runtime}" "${ivalice_core}" "${return_dir}" "${caller_dir}")
target_link_libraries(authored_caller_decision_reachability_test PRIVATE
  ivalice_native_return_epilogue ivalice_status_route_descriptor ivalice_return_authored_bridge)
ivalice_warnings(authored_caller_decision_reachability_test)
if(MSVC)
  target_compile_options(authored_caller_decision_reachability_test PRIVATE /WX)
else()
  target_compile_options(authored_caller_decision_reachability_test PRIVATE -Wpedantic -Werror)
endif()
add_test(NAME authored_caller_decision_reachability COMMAND authored_caller_decision_reachability_test)
set_tests_properties(authored_caller_decision_reachability PROPERTIES TIMEOUT 15
  PASS_REGULAR_EXPRESSION "CALLER_REACHABILITY_PASS upstream_rejected=4 parent_seeds_still_zero=2 skipped_stack_components=16 skipped_endpoint_components=20 full_skipped_producers=0 checks=[0-9]+")
