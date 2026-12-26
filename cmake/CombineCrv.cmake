# Linux: libcrv and LLVM's unwinder as one object in an archive of its own, for an
# executable to link where it refers to libcrv. The object's only global symbols are
# libcrv's `crv_*` functions, so the unwinder and Rust's runtime symbols stay out of
# the executable, and a DPI library that defines the same symbols links beside it.
#
#   cmake -DLD=<ld.lld> -DOBJCOPY=<llvm-objcopy> -DAR=<llvm-ar> -DINPUT=<stripped libcrv>
#         -DUNWIND=<libunwind.a> -DOUTPUT=<crv.a> -P CombineCrv.cmake

get_filename_component(dir "${OUTPUT}" DIRECTORY)
set(object "${dir}/crv.o")
# The unwinder's members are pulled in only for what libcrv refers to; the references
# to libc and libdl stay undefined for the executable's link to resolve.
execute_process(COMMAND "${LD}" -r -o "${object}" --whole-archive "${INPUT}" --no-whole-archive "${UNWIND}"
                COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${OBJCOPY}" --wildcard "--keep-global-symbol=crv_*" "${object}"
                COMMAND_ERROR_IS_FATAL ANY)
file(REMOVE "${OUTPUT}")
execute_process(COMMAND "${AR}" rcs "${OUTPUT}" "${object}" COMMAND_ERROR_IS_FATAL ANY)
