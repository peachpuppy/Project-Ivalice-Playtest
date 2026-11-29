# Portable fixed caller verifier; ABI comes from the separately bound parent
# adapter. No original-generation recipe or executable registration here.
if(BUILD_TESTING)
  add_library(ivalice_native_caller_decision STATIC runtime/ivalice_native_caller_decision.c)
  target_include_directories(ivalice_native_caller_decision PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
  target_link_libraries(ivalice_native_caller_decision PUBLIC
    ivalice_native_return_epilogue ivalice_status_route_descriptor)
  ivalice_warnings(ivalice_native_caller_decision)
  if(MSVC)
    target_compile_options(ivalice_native_caller_decision PRIVATE /WX)
  else()
    target_compile_options(ivalice_native_caller_decision PRIVATE -Wpedantic -Werror)
  endif()
endif()
