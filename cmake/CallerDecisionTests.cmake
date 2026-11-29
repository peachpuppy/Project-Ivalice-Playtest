# Existing authored prefix plus a new invented bank. Never a private package.
if(NOT TARGET return_cpu0_bank OR NOT TARGET ivalice_return_authored_bridge)
  message(FATAL_ERROR "Caller authored controls require the existing authored return fixture")
endif()
set(caller_recipe "")
foreach(input IN ITEMS tools/prepare_authored_caller_decision.py tools/caller_decision_profile.py
    tools/prepare_authored_cpu_banks.py tools/native_arm_admission.py tools/rendered_source.py
    tools/result_classification_profile.py tests/fixtures/caller-decision-v1/emission.json)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
  file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${input}" input_hash)
  string(APPEND caller_recipe "${input_hash}")
endforeach()
file(SHA256 "${ivalice_runtime}/runtime_arm.h" input_hash)
string(SHA256 caller_recipe "${caller_recipe}${input_hash}")
string(SUBSTRING "${caller_recipe}" 0 12 caller_id)
set(caller_dir "${CMAKE_CURRENT_BINARY_DIR}/authored-caller-decision-${caller_id}")
execute_process(COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare_authored_caller_decision.py"
  --source "${IVALICE_UPSTREAM_SOURCE_DIR}" --out "${caller_dir}"
  RESULT_VARIABLE caller_status)
if(NOT caller_status EQUAL 0)
  message(FATAL_ERROR "Could not prepare the invented caller-decision fixture")
endif()
add_library(caller_decision_cpu0_bank OBJECT "${caller_dir}/caller_authored_cpu0.c"
  "${caller_dir}/caller_authored_cpu0_dispatch.c" "${caller_dir}/caller_cpu0_identity.c")
target_include_directories(caller_decision_cpu0_bank PRIVATE "${ivalice_runtime}" "${ivalice_core}" "${caller_dir}")
target_compile_definitions(caller_decision_cpu0_bank PRIVATE NDS_STATIC_CPU=0)
add_executable(authored_caller_decision_test tests/caller_decision_test.c
  $<TARGET_OBJECTS:return_cpu0_bank> $<TARGET_OBJECTS:return_cpu1_bank>
  $<TARGET_OBJECTS:return_lower_bank> $<TARGET_OBJECTS:caller_decision_cpu0_bank>)
target_include_directories(authored_caller_decision_test PRIVATE
  "${ivalice_runtime}" "${ivalice_core}" "${return_dir}" "${caller_dir}")
# Test-only opaque-owner visibility compiles the caller implementation once.
target_link_libraries(authored_caller_decision_test PRIVATE
  ivalice_native_return_epilogue ivalice_status_route_descriptor ivalice_return_authored_bridge)
ivalice_warnings(authored_caller_decision_test)
if(MSVC)
  target_compile_options(authored_caller_decision_test PRIVATE /WX)
else()
  target_compile_options(authored_caller_decision_test PRIVATE -Wpedantic -Werror)
endif()
add_test(NAME authored_caller_decision_semantics COMMAND authored_caller_decision_test --semantics)
add_test(NAME authored_caller_decision_producer COMMAND authored_caller_decision_test --producer)
set_tests_properties(authored_caller_decision_semantics PROPERTIES TIMEOUT 30
  PASS_REGULAR_EXPRESSION "CALLER_DECISION_PASS semantic=1600 taken=960 skipped=640 producer=0 rejects=0 checks=[0-9]+")
set_tests_properties(authored_caller_decision_producer PROPERTIES TIMEOUT 30
  PASS_REGULAR_EXPRESSION "CALLER_DECISION_PASS semantic=0 taken=0 skipped=0 producer=320 rejects=37 checks=[0-9]+")
add_test(NAME authored_caller_decision_source COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_caller_decision.py")
set_tests_properties(authored_caller_decision_source PROPERTIES TIMEOUT 15)
include(cmake/CallerDecisionReachability.cmake)
