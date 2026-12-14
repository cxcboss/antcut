# Opt-in with CMAKE_PROJECT_TOP_LEVEL_INCLUDES. Do not alter normal builds.
function(antcut_candidate_link_maps)
    if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64"
       OR NOT ANTCUT_RUST_TIMELINE OR NOT ANTCUT_TARGET_PILOT OR NOT BUILD_TESTING)
        message(FATAL_ERROR "Windows candidate evidence requires x64/MSVC, tests and both Rust modules")
    endif()
    foreach(app IN ITEMS AntCut AntAssistant)
        target_link_options(${app} PRIVATE "$<$<CONFIG:Release>:/MAP:$<TARGET_FILE_DIR:${app}>/${app}.map>")
    endforeach()
    add_executable(candidate_project_restart "${CMAKE_SOURCE_DIR}/tests/windows_candidate_management/restart.cpp")
    target_link_libraries(candidate_project_restart PRIVATE antcore)
    add_executable(candidate_malformed_manager "${CMAKE_SOURCE_DIR}/tests/windows_candidate_faults/faulty-helper.cpp")
    target_link_libraries(candidate_malformed_manager PRIVATE Qt6::Core)
    find_program(ANTCUT_GATE_PYTHON NAMES python python3 REQUIRED)
    # Windows CTest otherwise omits the APPLE-only native journey. Register explicit
    # packaged tests without affecting the normal pre-deployment CTest run.
    foreach(suite IN ITEMS ux_target ux_journeys ux_adaptive windows_candidate windows_candidate_management windows_candidate_faults)
        foreach(platform IN ITEMS offscreen windows)
            set(name "candidate_${suite}_${platform}")
            add_test(NAME ${name} COMMAND "${ANTCUT_GATE_PYTHON}"
                "${CMAKE_SOURCE_DIR}/scripts/windows-candidate/proof.py" journey "${suite}" "${platform}")
            set_tests_properties(${name} PROPERTIES LABELS candidate-package TIMEOUT 320 RUN_SERIAL TRUE)
        endforeach()
    endforeach()
endfunction()
cmake_language(DEFER CALL antcut_candidate_link_maps)
