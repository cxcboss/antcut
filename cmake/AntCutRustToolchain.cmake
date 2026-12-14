# Fixed compiler/runtime for the two independent stage-1 Rust crates.
# OFF/OFF preserves builds without invoking Rust or requiring installation.
find_program(ANTCUT_RUSTC rustc REQUIRED)
find_program(ANTCUT_CARGO cargo REQUIRED)
execute_process(COMMAND "${ANTCUT_RUSTC}" --version
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" RESULT_VARIABLE rust_status
    OUTPUT_VARIABLE rust_version OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND "${ANTCUT_CARGO}" --version
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" RESULT_VARIABLE cargo_status
    OUTPUT_VARIABLE cargo_version OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT rust_status EQUAL 0 OR NOT cargo_status EQUAL 0
   OR NOT rust_version MATCHES "^rustc 1[.]92[.]0( |$)"
   OR NOT cargo_version MATCHES "^cargo 1[.]92[.]0( |$)")
    message(FATAL_ERROR "Rust pilots require the pinned Rust/Cargo 1.92.0, got: ${rust_version}; ${cargo_version}")
endif()
message(STATUS "AntCut Rust pilots: ${rust_version}; ${cargo_version}")
