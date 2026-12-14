# Reversible pilot: consumers need no Rust installation with the default OFF.
# Cargo output belongs to this CMake tree, never to the source checkout.
function(antcut_enable_rust target)
    find_program(ANTCUT_CARGO cargo REQUIRED)
    if(APPLE)
        if(CMAKE_OSX_ARCHITECTURES)
            set(arch "${CMAKE_OSX_ARCHITECTURES}")
        else()
            set(arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
        endif()
        if(arch MATCHES "^(arm64|aarch64)$")
            set(triple aarch64-apple-darwin)
        elseif(arch MATCHES "^(x86_64|amd64)$")
            set(triple x86_64-apple-darwin)
        else()
            message(FATAL_ERROR "Rust pilot: select one macOS CPU per build; universal binaries must be assembled from verified slices.")
        endif()
        if(CMAKE_OSX_DEPLOYMENT_TARGET)
            list(APPEND cargo_env "MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
        endif()
        set(archive libantcut_gap_kernel.a)
    elseif(WIN32 AND MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "[Aa][Rr][Mm]")
        set(triple x86_64-pc-windows-msvc)
        set(archive antcut_gap_kernel.lib)
    else()
        message(FATAL_ERROR "Unsupported platform/toolchain for Rust timeline pilot.")
    endif()
    set(crate "${CMAKE_CURRENT_SOURCE_DIR}/rust/timeline-core")
    set(out "${CMAKE_CURRENT_BINARY_DIR}/rust-target")
    set(lib "${out}/${triple}/release/${archive}")
    add_custom_command(OUTPUT "${lib}"
        COMMAND "${CMAKE_COMMAND}" -E env ${cargo_env} "${ANTCUT_CARGO}" build
            --manifest-path "${crate}/Cargo.toml" --release --target "${triple}" --target-dir "${out}" --locked --offline
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        DEPENDS "${crate}/Cargo.toml" "${crate}/Cargo.lock" "${crate}/src/lib.rs"
                "${CMAKE_CURRENT_SOURCE_DIR}/rust-toolchain.toml" VERBATIM)
    add_custom_target(antcut_rust_build DEPENDS "${lib}")
    add_library(antcut_rust_timeline STATIC IMPORTED GLOBAL)
    set_target_properties(antcut_rust_timeline PROPERTIES IMPORTED_LOCATION "${lib}")
    add_dependencies(antcut_rust_timeline antcut_rust_build)
    target_link_libraries(${target} PRIVATE antcut_rust_timeline)
    # Scope this define to the sole bridge TU, so OFF requires no Rust symbols.
    set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/core/timelineactions.cpp" APPEND PROPERTY COMPILE_DEFINITIONS ANTCUT_USE_RUST_TIMELINE)
    if(WIN32)
        # Native dependencies of Rust std on the MSVC target, resolved by the SDK.
        target_link_libraries(${target} PRIVATE advapi32 bcrypt dbghelp kernel32 ntdll userenv ws2_32)
    endif()
endfunction()
