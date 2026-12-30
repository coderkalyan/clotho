# Applies every patches/slang-*.patch to slang's FetchContent-vendored checkout,
# as CMake's PATCH_COMMAND for the `slang` FetchContent_Declare in the top-level
# CMakeLists.txt. Runs with the working directory set to slang's SOURCE_DIR (that
# is how ExternalProject/FetchContent invoke PATCH_COMMAND), so every `git apply`
# below targets the right tree with no path passed in.
#
# The set is globbed and sorted rather than listed, so adding a patch is one file
# and no build-system edit. The patches are applied in name order, and one may
# change lines at or next to those an earlier one changed.
#
# CMake reruns a FetchContent dependency's patch step whenever the step's recorded
# command hash changes (for example, editing this script or a patch file), so the
# checkout may already carry all of the patches or some of them. A patch that a later
# one overlaps cannot be recognized until the later one is off, so the patches that are
# present first come off in reverse order, and then all of them go on.
#
# That cannot take off a patch that has since been edited or deleted, which is common in
# the sources that CI restores from a cache. CI therefore discards every change first.
# Elsewhere that could delete someone's own edits to slang.
file(GLOB patch_files "${PATCH_DIR}/slang-*.patch")
list(SORT patch_files)
if(patch_files STREQUAL "")
  message(FATAL_ERROR "No slang-*.patch found in ${PATCH_DIR}")
endif()

# Without a .git here, git would reset the repository around this directory.
if(DEFINED ENV{GITHUB_ACTIONS} AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
  execute_process(COMMAND git reset --quiet --hard COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND git clean --quiet -d -x --force COMMAND_ERROR_IS_FATAL ANY)
else()
  set(reversed_files ${patch_files})
  list(REVERSE reversed_files)
  foreach(patch_file IN LISTS reversed_files)
    # Fails, and changes nothing, when the patch is not there.
    execute_process(COMMAND git apply --reverse "${patch_file}" OUTPUT_QUIET ERROR_QUIET)
  endforeach()
endif()

foreach(patch_file IN LISTS patch_files)
  execute_process(COMMAND git apply "${patch_file}" RESULT_VARIABLE apply_result)
  if(NOT apply_result EQUAL 0)
    message(FATAL_ERROR "Failed to apply ${patch_file} to slang's vendored source")
  endif()
endforeach()
