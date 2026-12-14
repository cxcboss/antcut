# Generate a real cold Studio dialogue fixture, then verify it in Qt. No real
# provider calls (the fixture owns a localhost recorded-response server).
cmake_minimum_required(VERSION 3.24)
foreach(arg FIXTURE_EXEC UI_EXEC TEST_SOURCE WORK_DIR)
    if(NOT DEFINED ${arg} OR "${${arg}}" STREQUAL "")
        message(FATAL_ERROR "Missing native dialogue fixture argument ${arg}")
    endif()
endforeach()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(scratch "${WORK_DIR}/native-${suffix}")
file(MAKE_DIRECTORY "${scratch}/tmp" "${scratch}/home" "${scratch}/screens")
set(test_env
    "${CMAKE_COMMAND}" -E env
    "HOME=${scratch}/home" "TMPDIR=${scratch}/tmp" "TMP=${scratch}/tmp" "TEMP=${scratch}/tmp"
    "QT_QPA_PLATFORM=offscreen" "QT_QUICK_BACKEND=software"
    "ANTCUT_TYPED_INTENT_ENABLE=1" "ANTCUT_STRUCTURED_INTENT_ENABLE=1"
    "ANTCUT_CREATIVE_DRAFT_ENABLE=1"
    "HTTP_PROXY=http://127.0.0.1:1" "HTTPS_PROXY=http://127.0.0.1:1"
    "ALL_PROXY=http://127.0.0.1:1" "NO_PROXY=127.0.0.1,localhost"
)
set(meta "${scratch}/dialogue.json")
execute_process(COMMAND ${test_env} "${FIXTURE_EXEC}" --dialogue-fixture "${meta}"
    RESULT_VARIABLE generated TIMEOUT 270)
if(NOT generated STREQUAL "0")
    message(FATAL_ERROR "Native dialogue fixture failed: ${generated}; preserved ${scratch}")
endif()
execute_process(COMMAND ${test_env}
    "ANTCUT_DIALOGUE_FIXTURE_JSON=${meta}" "ANTCUT_INSPECTOR_SCREENSHOTS=${scratch}/screens"
    "${UI_EXEC}" -input "${TEST_SOURCE}"
    RESULT_VARIABLE tested TIMEOUT 140)
if(NOT tested STREQUAL "0")
    message(FATAL_ERROR "Native dialogue UI failed: ${tested}; preserved ${scratch}")
endif()
# Remove only this test's newly generated fixtures; keep screenshot evidence.
file(REMOVE_RECURSE "${scratch}/tmp" "${scratch}/home")
message(STATUS "Native dialogue UI passed; screenshots: ${scratch}/screens")
