# Draft disjoint fragment. Not included by main CMake until its separate review.
# Caller supplies the existing validated private sync manifest, objects and path
# guards; operational permission remains OFF for disabled and guarded images.
function(ivalice_add_caller_decision_private)
  if(NOT IVALICE_PRIVATE_CALLER_DECISION_DIR OR
     NOT IVALICE_PRIVATE_CALLER_DECISION_DIR STREQUAL sync_input_dir)
    message(FATAL_ERROR "One separately validated return-epilogue input required")
  endif()
  string(JSON ep_profile GET "${sync_manifest}" profile)
  string(JSON ep_gate GET "${sync_manifest}" run_gate)
  string(JSON ep_permission GET "${sync_manifest}" run_permission)
  if(NOT ep_profile STREQUAL "native-caller-decision-notrun-v1" OR
     NOT ep_permission STREQUAL "OFF" OR
     (IVALICE_CALLER_DECISION_ENABLE_RUN AND NOT ep_gate STREQUAL "guarded") OR
     (NOT IVALICE_CALLER_DECISION_ENABLE_RUN AND NOT ep_gate STREQUAL "disabled"))
    message(FATAL_ERROR "Exact new compile-time gate and operational OFF required")
  endif()
  if(NOT TARGET ivalice_classification_authored_bridge OR NOT TARGET ivalice_native_caller_decision)
    message(FATAL_ERROR "Reviewed shared runtime and bridge targets required")
  endif()
  string(JSON ep_legacy GET "${sync_manifest}" legacy_cases)
  ivalice_sync_private_path("${ep_legacy}")
  foreach(spec IN ITEMS "status_return_bank|route-bank|status_return_arm9"
      "caller_exchange_bank|exchange-bank|caller_exchange_arm9"
      "result_classification_bank|classification-bank|result_classification_arm9"
      "post_classification_bank|post-bank|post_classification_arm9"
      "return_epilogue_bank|return-bank|return_epilogue_arm9"
      "caller_decision_bank|caller-bank|caller_decision_arm9")
    string(REPLACE "|" ";" parts "${spec}")
    list(GET parts 0 bank)
    list(GET parts 1 folder)
    list(GET parts 2 stem)
    add_library(${bank} OBJECT "${sync_input_dir}/${folder}/${stem}.c"
      "${sync_input_dir}/${folder}/${stem}_dispatch.c" "${sync_input_dir}/${folder}/${stem}_identity.c")
    target_include_directories(${bank} PRIVATE "${ivalice_runtime}" "${ivalice_core}")
    target_compile_definitions(${bank} PRIVATE NDS_STATIC_CPU=0)
    if(NOT bank STREQUAL "return_epilogue_bank" AND NOT bank STREQUAL "caller_decision_bank")
      target_compile_definitions(${bank} PRIVATE NDS_PROFILE_MEM_TIMING=1)
    endif()
  endforeach()
  add_library(ivalice_return_epilogue_abi STATIC runtime/ivalice_native_return_epilogue_abi.c)
  target_include_directories(ivalice_return_epilogue_abi PRIVATE
    "${ivalice_runtime}" "${ivalice_core}" "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
  ivalice_warnings(ivalice_return_epilogue_abi)
  if(MSVC)
    target_compile_options(ivalice_return_epilogue_abi PRIVATE /WX)
  else()
    target_compile_options(ivalice_return_epilogue_abi PRIVATE -Wpedantic -Werror)
  endif()
  add_executable(native_caller_decision_test tests/native_caller_decision_harness.c "${ep_legacy}"
    "${sync_input_dir}/native_delay_cases.c" "${sync_input_dir}/native_protocol_cases.c"
    "${sync_input_dir}/native_post_sync_cases.c" "${sync_input_dir}/native_exmem_cases.c"
    "${sync_input_dir}/native_record_clear_cases.c" "${sync_input_dir}/native_status_return_cases.c"
    "${sync_input_dir}/native_caller_exchange_cases.c" "${sync_input_dir}/native_result_classification_cases.c"
    "${sync_input_dir}/native_post_classification_cases.c" "${sync_input_dir}/native_return_epilogue_cases.c"
    "${sync_input_dir}/native_caller_decision_cases.c"
    ${sync_objects} $<TARGET_OBJECTS:status_return_bank> $<TARGET_OBJECTS:caller_exchange_bank>
    $<TARGET_OBJECTS:result_classification_bank> $<TARGET_OBJECTS:post_classification_bank>
    $<TARGET_OBJECTS:return_epilogue_bank> $<TARGET_OBJECTS:caller_decision_bank>)
  target_link_libraries(native_caller_decision_test PRIVATE ivalice_classification_authored_bridge
    ivalice_native_exmem_extension ivalice_native_record_clear
    ivalice_native_status_return ivalice_native_caller_exchange ivalice_native_result_classification
    ivalice_native_post_classification ivalice_native_return_epilogue ivalice_return_epilogue_abi ivalice_native_caller_decision)
  target_compile_definitions(native_caller_decision_test PRIVATE
    IVNCD_APPROVED_RUN=$<BOOL:${IVALICE_CALLER_DECISION_ENABLE_RUN}>)
  if(IVALICE_CALLER_DECISION_ENABLE_RUN)
    file(SHA256 "${sync_input_dir}/${sync_manifest_name}" ep_manifest_sha256)
    target_compile_definitions(native_caller_decision_test PRIVATE IVNCD_ENTRY_TOKEN="${ep_manifest_sha256}")
  endif()
  ivalice_warnings(native_caller_decision_test)
  # NEVER add the original executable to CTest or execute_process.
endfunction()
