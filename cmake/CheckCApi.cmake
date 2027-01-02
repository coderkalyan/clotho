# Fails unless the sv* functions that the runtime library LIBRARY defines are the ones
# that LIST (src/runtime/CApi.def) names.
#
#   cmake -DNM=<llvm-nm> -DLIBRARY=<library> -DLIST=<CApi.def> -P CheckCApi.cmake

execute_process(COMMAND "${NM}" --defined-only "${LIBRARY}" OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
# Mach-O names have a leading underscore.
string(REGEX MATCHALL " T _?sv[A-Z][A-Za-z0-9_]*" defined "${symbols}")
list(TRANSFORM defined REPLACE "^ T _?" "")
file(STRINGS "${LIST}" listed REGEX "^CLOTHO_C_API\\(")
list(TRANSFORM listed REPLACE "^CLOTHO_C_API\\((.+)\\)$" "\\1")
list(SORT defined)
list(SORT listed)
if(NOT defined STREQUAL listed)
  message(FATAL_ERROR "${LIST} lists\n  ${listed}\nbut ${LIBRARY} defines\n  ${defined}")
endif()
