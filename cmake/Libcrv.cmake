# libcrv, the constraint solver (libcrv/), as the static library cargo builds from its C
# interface (libcrv/c). Defines the target clotho_crv, which a target links to use
# crv.h or crv.hpp, and clotho_crv_library, the library's path.

set(clotho_crv_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/libcrv")
set(clotho_crv_install_hint
    "It builds libcrv/. Install rustup (https://rustup.rs): libcrv/rust-toolchain.toml pins the "
    "Rust version, which rustup installs.")
string(CONCAT clotho_crv_install_hint ${clotho_crv_install_hint})

find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{CARGO_HOME}/bin" "$ENV{HOME}/.cargo/bin"
             "$ENV{USERPROFILE}/.cargo/bin" DOC "cargo, used to build libcrv")
if(NOT CARGO_EXECUTABLE)
  message(FATAL_ERROR "cargo was not found. ${clotho_crv_install_hint}")
endif()
# Run in libcrv/, where rustup finds the pinned toolchain.
execute_process(COMMAND "${CARGO_EXECUTABLE}" --version WORKING_DIRECTORY "${clotho_crv_source_dir}"
                RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "`cargo --version` failed in libcrv/:\n${error}\n${clotho_crv_install_hint}")
endif()
file(STRINGS "${clotho_crv_source_dir}/Cargo.toml" msrv REGEX "^rust-version *=")
string(REGEX MATCH "[0-9]+[.][0-9]+" msrv "${msrv}")
string(REGEX MATCH "[0-9]+[.][0-9]+[.][0-9]+" cargo_version "${output}")
if(cargo_version VERSION_LESS msrv)
  message(FATAL_ERROR "libcrv needs Rust ${msrv} or newer, but ${CARGO_EXECUTABLE} is ${cargo_version}. "
                      "${clotho_crv_install_hint}")
endif()

# The Rust target of what CMake builds for.
set(CLOTHO_RUST_TARGET "" CACHE STRING "Rust target libcrv is built for (empty: the one CMake builds for)")
set(clotho_rust_target "${CLOTHO_RUST_TARGET}")
if(NOT clotho_rust_target)
  set(processor "${CMAKE_SYSTEM_PROCESSOR}")
  if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(processor "${CMAKE_OSX_ARCHITECTURES}")
  endif()
  if(processor MATCHES "^(x86_64|AMD64)$")
    set(arch x86_64)
  elseif(processor MATCHES "^(aarch64|arm64|ARM64)$")
    set(arch aarch64)
  else()
    message(FATAL_ERROR "No Rust target is known for the processor '${processor}'; pass -DCLOTHO_RUST_TARGET=<triple>")
  endif()
  if(APPLE)
    set(clotho_rust_target ${arch}-apple-darwin)
  elseif(WIN32 AND MSVC)
    set(clotho_rust_target ${arch}-pc-windows-msvc)
  elseif(WIN32)
    set(clotho_rust_target ${arch}-pc-windows-gnullvm)
  else()
    set(clotho_rust_target ${arch}-unknown-linux-gnu)
  endif()
endif()

get_filename_component(cargo_dir "${CARGO_EXECUTABLE}" DIRECTORY)
find_program(RUSTC_EXECUTABLE rustc HINTS "${cargo_dir}" NO_DEFAULT_PATH)
find_program(RUSTC_EXECUTABLE rustc)
execute_process(COMMAND "${RUSTC_EXECUTABLE}" --print target-libdir --target ${clotho_rust_target}
                WORKING_DIRECTORY "${clotho_crv_source_dir}"
                OUTPUT_VARIABLE target_libdir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT IS_DIRECTORY "${target_libdir}")
  message(FATAL_ERROR "Rust's standard library for ${clotho_rust_target} is not installed; run "
                      "`rustup target add ${clotho_rust_target}` in libcrv/")
endif()

# Fetch the crates now, so that the build itself needs no network. Only the first
# configuration and one after Cargo.lock changes download anything.
set(fetch "${CARGO_EXECUTABLE}" fetch --locked --target ${clotho_rust_target})
execute_process(COMMAND ${fetch} --offline WORKING_DIRECTORY "${clotho_crv_source_dir}"
                RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
if(NOT status EQUAL 0)
  execute_process(COMMAND ${fetch} WORKING_DIRECTORY "${clotho_crv_source_dir}"
                  RESULT_VARIABLE status ERROR_VARIABLE error)
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "`cargo fetch` failed in libcrv/:\n${error}")
  endif()
endif()

set(clotho_crv_target_dir "${CMAKE_CURRENT_BINARY_DIR}/cargo")
if(MSVC)
  set(clotho_crv_name crv_c.lib)
else()
  set(clotho_crv_name libcrv_c.a)
endif()
set(clotho_crv_library "${clotho_crv_target_dir}/${clotho_rust_target}/release/${clotho_crv_name}")
set(clotho_crv_environment "")
if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
  set(clotho_crv_environment "MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
file(GLOB_RECURSE clotho_crv_sources CONFIGURE_DEPENDS "${clotho_crv_source_dir}/src/*.rs"
     "${clotho_crv_source_dir}/c/src/*.rs")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${clotho_crv_source_dir}/Cargo.toml"
             "${clotho_crv_source_dir}/Cargo.lock" "${clotho_crv_source_dir}/rust-toolchain.toml")
# Always the release profile, whatever the build type: the simulator's users and
# executables run this code. One job: the crates depend on one another in a chain,
# and the outer build runs its own jobs beside this one.
add_custom_command(
  OUTPUT "${clotho_crv_library}"
  COMMAND ${CMAKE_COMMAND} -E env ${clotho_crv_environment}
          "${CARGO_EXECUTABLE}" build --release --offline --locked --package libcrv-c --jobs 1
          --target ${clotho_rust_target} --target-dir "${clotho_crv_target_dir}"
  DEPENDS ${clotho_crv_sources} "${clotho_crv_source_dir}/Cargo.toml" "${clotho_crv_source_dir}/c/Cargo.toml"
          "${clotho_crv_source_dir}/Cargo.lock" "${clotho_crv_source_dir}/rust-toolchain.toml"
  WORKING_DIRECTORY "${clotho_crv_source_dir}"
  COMMENT "Building libcrv with cargo"
  VERBATIM)
add_custom_target(clotho_crv_build DEPENDS "${clotho_crv_library}")

add_library(clotho_crv INTERFACE)
add_dependencies(clotho_crv clotho_crv_build)
target_include_directories(clotho_crv INTERFACE "${clotho_crv_source_dir}/c/include")
target_link_libraries(clotho_crv INTERFACE "${clotho_crv_library}")
# What Rust's standard library uses of the system's.
if(WIN32)
  target_link_libraries(clotho_crv INTERFACE ntdll userenv ws2_32 dbghelp synchronization)
elseif(NOT APPLE)
  find_package(Threads REQUIRED)
  target_link_libraries(clotho_crv INTERFACE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
