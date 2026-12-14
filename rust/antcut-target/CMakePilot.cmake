# Explicit gated rollout. OFF preserves the v0.8.8 helper/toolchain with no Cargo dependency.
option(ANTCUT_TARGET_PILOT "Enable the Rust local single-clip target pilot" OFF)
if(ANTCUT_TARGET_PILOT)
  find_program(ANT_CARGO cargo REQUIRED)
  set(ANT_TARGET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/rust/antcut-target")
  if(APPLE)
    if(CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
      message(FATAL_ERROR "The target pilot currently validates Apple arm64 only")
    endif()
    set(ANT_RUST_TRIPLE aarch64-apple-darwin)
    set(ANT_RUST_NAME libantcut_target.a)
    set(ANT_RUST_MAC_ENV "MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
      set(ANT_RUST_MAC_ENV "MACOSX_DEPLOYMENT_TARGET=15.0")
    endif()
  elseif(WIN32 AND MSVC)
    set(ANT_RUST_TRIPLE x86_64-pc-windows-msvc)
    set(ANT_RUST_NAME antcut_target.lib)
  else()
    message(FATAL_ERROR "The target pilot requires Apple arm64 or Windows x64/MSVC")
  endif()
  set(ANT_RUST_OUT "${CMAKE_CURRENT_BINARY_DIR}/cargo-target")
  set(ANT_TARGET_LIB "${ANT_RUST_OUT}/${ANT_RUST_TRIPLE}/release/${ANT_RUST_NAME}")
  add_custom_command(OUTPUT "${ANT_TARGET_LIB}"
    COMMAND "${CMAKE_COMMAND}" -E env ${ANT_RUST_MAC_ENV} "CARGO_TARGET_DIR=${ANT_RUST_OUT}"
      "${ANT_CARGO}" build --lib --locked --offline --release --target "${ANT_RUST_TRIPLE}" --manifest-path "${ANT_TARGET_DIR}/Cargo.toml"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    DEPENDS "${ANT_TARGET_DIR}/Cargo.toml" "${ANT_TARGET_DIR}/Cargo.lock" "${ANT_TARGET_DIR}/src/lib.rs"
            "${CMAKE_CURRENT_SOURCE_DIR}/rust-toolchain.toml"
    VERBATIM)
  add_custom_target(ant_target_rust DEPENDS "${ANT_TARGET_LIB}")
  set(ANT_TARGET_SWIFT_DEPS "${ANT_TARGET_DIR}/include/antcut_target.h" "${ANT_TARGET_DIR}/include/module.modulemap")
  set(ANT_TARGET_SWIFT_FLAGS -DANTCUT_TARGET_PILOT -I "${ANT_TARGET_DIR}/include")
endif()
