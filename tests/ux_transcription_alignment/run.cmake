if(NOT DEFINED TEST_EXEC OR NOT DEFINED TEST_SOURCE OR NOT DEFINED TEST_ROOT)
    message(FATAL_ERROR "Missing native transcription alignment configuration")
endif()
# Actual synthetic spoken WAV used by the existing real Whisper UI gate.
# Missing/wrong input is a failure, never a skipped/pass result.
set(wav "$ENV{ANTCUT_TRANSCRIPTION_ALIGNMENT_WAV}")
if(wav STREQUAL "")
    set(wav "$ENV{ANTCUT_ASR_UI_SAMPLE}")
endif()
if(NOT EXISTS "${wav}")
    message(FATAL_ERROR "Pinned synthetic speech WAV unavailable")
endif()
file(SHA256 "${wav}" actual)
if(NOT actual STREQUAL "0df172a90ebcd89d8aab5660ad972b7458b7c7cea380b30749e7f29946279541")
    message(FATAL_ERROR "Unexpected synthetic speech WAV SHA256")
endif()
string(RANDOM LENGTH 14 ALPHABET 0123456789abcdef nonce)
set(root "${TEST_ROOT}/antcut-transcription-alignment-${nonce}")
if(EXISTS "${root}")
    message(FATAL_ERROR "Isolated root collision")
endif()
file(MAKE_DIRECTORY "${root}")
file(WRITE "${root}/marker" "antcut-transcription-alignment-v1")
foreach(phase IN ITEMS seed cold)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
        "QT_QPA_PLATFORM=offscreen" "QT_QUICK_BACKEND=software"
        "ANTCUT_ALIGNMENT_ROOT=${root}" "ANTCUT_ALIGNMENT_PHASE=${phase}"
        "ANTCUT_ALIGNMENT_WAV=${wav}"
        "${TEST_EXEC}" -input "${TEST_SOURCE}"
        RESULT_VARIABLE result TIMEOUT 600)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Actual native transcription phase ${phase} failed: ${result}. Synthetic evidence retained.")
    endif()
endforeach()
if(NOT EXISTS "${root}/proof.json" OR NOT EXISTS "${root}/cold.mp4")
    message(FATAL_ERROR "Missing actual seed or cold export")
endif()
message(STATUS "Native right-click transcription alignment seed/cold verified in isolated root")
