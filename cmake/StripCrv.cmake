# Copies the static library INPUT to OUTPUT without the members that are Rust's copy
# of compiler-rt's builtins: an executable links compiler-rt itself, and they are
# more than half of the library. AR is llvm-ar.
#
#   cmake -DAR=<llvm-ar> -DINPUT=<library> -DOUTPUT=<copy> -P StripCrv.cmake

configure_file("${INPUT}" "${OUTPUT}" COPYONLY)
execute_process(COMMAND "${AR}" t "${OUTPUT}" OUTPUT_VARIABLE members COMMAND_ERROR_IS_FATAL ANY)
string(REGEX REPLACE "\r?\n" ";" members "${members}")
# compiler_builtins-<hash>...o is the Rust crate's code, <hash>-<name>.o its C files.
list(FILTER members INCLUDE REGEX "^(compiler_builtins-|[0-9a-f]+-[A-Za-z0-9_]+[.]o$)")
# In batches, for the length of a Windows command line.
list(LENGTH members count)
while(count GREATER 0)
  list(SUBLIST members 0 100 batch)
  execute_process(COMMAND "${AR}" d "${OUTPUT}" ${batch} COMMAND_ERROR_IS_FATAL ANY)
  list(REMOVE_ITEM members ${batch})
  list(LENGTH members count)
endwhile()
