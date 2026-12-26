# Fails when the executable EXE has a symbol named crv_*, rust_* or Unwind_* (with any
# leading underscores, as Mach-O names have one more).
#
#   cmake -DNM=<llvm-nm> -DEXE=<executable> -P CheckSymbols.cmake

execute_process(COMMAND "${NM}" "${EXE}" OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[^ \r\n\t]+" tokens "${symbols}")
set(found "")
foreach(token IN LISTS tokens)
  if(token MATCHES "^_*(crv_|rust_|Unwind_)")
    list(APPEND found "${token}")
  endif()
endforeach()
if(found)
  message(FATAL_ERROR "${EXE} has symbols of libcrv, its Rust runtime or the unwinder: ${found}")
endif()
