# Formats the lines that differ from HEAD, staged or not, with the project's
# .clang-format. Run by the `format` target (cmake -P) with ${GIT_CLANG_FORMAT} and
# ${SOURCE_DIR} set.
#
# Only changed lines: most of the tree predates the format file, and formatting whole
# files would bury each change in reflowed code it did not touch.
execute_process(COMMAND "${GIT_CLANG_FORMAT}" --force
                WORKING_DIRECTORY "${SOURCE_DIR}"
                RESULT_VARIABLE status)
# git-clang-format exits 1 when it changed files and 2 on an error.
if(NOT status EQUAL 0 AND NOT status EQUAL 1)
  message(FATAL_ERROR "git-clang-format failed with status ${status}")
endif()
