# Focused invented parent-owner isolation only; no private inputs/executable.
add_executable(authored_return_storage_test tests/return_epilogue_storage_test.c
  $<TARGET_OBJECTS:return_cpu0_bank> $<TARGET_OBJECTS:return_cpu1_bank>
  $<TARGET_OBJECTS:return_lower_bank>)
target_include_directories(authored_return_storage_test PRIVATE
  "${ivalice_runtime}" "${ivalice_core}" "${return_dir}")
# The test includes the implementation to inspect private owner extents. Link
# its dependencies, avoiding a second copy of the return implementation itself.
target_link_libraries(authored_return_storage_test PRIVATE
  ivalice_native_post_classification ivalice_return_authored_bridge)
ivalice_warnings(authored_return_storage_test)
if(MSVC)
  target_compile_options(authored_return_storage_test PRIVATE /WX)
else()
  target_compile_options(authored_return_storage_test PRIVATE -Wpedantic -Werror)
endif()
add_test(NAME authored_return_storage COMMAND authored_return_storage_test)
set_tests_properties(authored_return_storage PROPERTIES TIMEOUT 15
  PASS_REGULAR_EXPRESSION "RETURN_STORAGE_PASS owners=5 rejects=[0-9]+ checks=[0-9]+")
