cmake_minimum_required(VERSION 3.25)
project(IvaliceCallerEntryControls LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
include(CTest)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(ivalice_tests "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
get_filename_component(ivalice_repo "${ivalice_tests}/.." ABSOLUTE)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/invented_package.c"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/package_controls.py"
    --out "${CMAKE_CURRENT_BINARY_DIR}/invented_package.c"
  DEPENDS package_controls.py "${ivalice_repo}/tools/caller_decision_profile.py"
    "${ivalice_repo}/tools/caller_decision_package.py" VERBATIM)
# Compile-only harness and public metadata. Undefined historical runtime names
# intentionally remain unlinked; no original input or executable is produced.
add_library(caller_authored_harness_compile OBJECT
  "${ivalice_tests}/native_caller_decision_harness.c"
  "${CMAKE_CURRENT_BINARY_DIR}/invented_package.c")
target_include_directories(caller_authored_harness_compile PRIVATE "${ivalice_repo}/runtime")
if(MSVC)
  target_compile_options(caller_authored_harness_compile PRIVATE /W4)
else()
  target_compile_options(caller_authored_harness_compile PRIVATE -Wall -Wextra -Wpedantic)
endif()
foreach(variant IN ITEMS default guarded)
  add_executable(caller_entry_${variant} entry.c)
  target_include_directories(caller_entry_${variant} PRIVATE "${ivalice_tests}")
  if(MSVC)
    target_compile_options(caller_entry_${variant} PRIVATE /W4 /WX)
  else()
    target_compile_options(caller_entry_${variant} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endforeach()
target_compile_definitions(caller_entry_guarded PRIVATE IVNCD_APPROVED_RUN=1 IVNCD_ENTRY_TOKEN="authored-exact-token")
# This probe only compiles invented stub code. Missing-token guarded builds
# must fail before an executable exists; no original inputs or runtime linked.
try_compile(missing_token_accepted "${CMAKE_CURRENT_BINARY_DIR}/missing-token"
  SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/entry.c"
  CMAKE_FLAGS "-DINCLUDE_DIRECTORIES=${ivalice_tests}"
  COMPILE_DEFINITIONS -DIVNCD_APPROVED_RUN=1 OUTPUT_VARIABLE missing_token_output)
if(missing_token_accepted OR NOT missing_token_output MATCHES "exact manifest token")
  message(FATAL_ERROR "Guarded missing-token compile must fail at its explicit entry guard")
endif()
add_test(NAME caller_authored_entry_controls COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/entry_controls.py"
  --default "$<TARGET_FILE:caller_entry_default>" --guarded "$<TARGET_FILE:caller_entry_guarded>")
set_tests_properties(caller_authored_entry_controls PROPERTIES TIMEOUT 15)
