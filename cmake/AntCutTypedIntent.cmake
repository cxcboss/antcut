# A separate developer-only host pilot. OFF requires no extra Rust dependencies.
function(antcut_enable_typed_intent target)
    set(dir "${CMAKE_CURRENT_SOURCE_DIR}/rust/intent-contract")
    if(APPLE)
        if(CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
            message(FATAL_ERROR "Typed intent pilot is currently qualified on macOS arm64 only")
        endif()
        set(triple aarch64-apple-darwin)
        set(libname libantcut_intent_contract.a)
        # Native proc-macro dylibs must load on the build host. Setting the
        # cross-target deployment environment for *host* proc macros caused
        # dyld LINKEDIT alignment failures on the validation macOS 27 SDK.
        # The native Rust default deployment minimum is <= our app's 15.0.
        # CMake still enforces the actual app deployment target.
        execute_process(COMMAND "${ANTCUT_RUSTC}" -vV OUTPUT_VARIABLE host OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT host MATCHES "host: aarch64-apple-darwin")
            message(FATAL_ERROR "Typed intent host proc macros require native arm64 Rust")
        endif()
        set(macenv "--unset=MACOSX_DEPLOYMENT_TARGET")
        set(targetarg)
        set(output_suffix "release/${libname}")
    elseif(WIN32 AND MSVC)
        set(triple x86_64-pc-windows-msvc)
        set(libname antcut_intent_contract.lib)
        set(targetarg --target "${triple}")
        set(output_suffix "${triple}/release/${libname}")
    else()
        message(FATAL_ERROR "Typed intent pilot requires macOS arm64 or Windows x64/MSVC")
    endif()
    set(out "${CMAKE_CURRENT_BINARY_DIR}/typed-intent-rust-host")
    set(lib "${out}/${output_suffix}")
    file(GLOB rust_sources CONFIGURE_DEPENDS "${dir}/src/*.rs")
    add_custom_command(OUTPUT "${lib}"
        COMMAND "${CMAKE_COMMAND}" -E env ${macenv} "CARGO_TARGET_DIR=${out}"
            "${ANTCUT_CARGO}" build --lib --locked --offline --release ${targetarg} --manifest-path "${dir}/Cargo.toml"
        DEPENDS "${dir}/Cargo.toml" "${dir}/Cargo.lock" ${rust_sources} "${CMAKE_CURRENT_SOURCE_DIR}/rust-toolchain.toml"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
    add_custom_target(ant_typed_intent_rust DEPENDS "${lib}")
    add_dependencies(${target} ant_typed_intent_rust)
    target_compile_definitions(${target} PRIVATE ANTCUT_TYPED_INTENT_PILOT=1)
    target_include_directories(${target} PRIVATE "${dir}/native")
    target_link_libraries(${target} PUBLIC "${lib}")
    if(APPLE)
        target_link_libraries(${target} PUBLIC "-framework Security" "-framework SystemConfiguration")
    elseif(WIN32)
        target_link_libraries(${target} PUBLIC ws2_32 userenv bcrypt ntdll advapi32)
    endif()
endfunction()
