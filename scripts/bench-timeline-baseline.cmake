# CMAKE_PROJECT_INCLUDE for an untouched checkout of tag v0.8.8 only.
# The driver always comes from the candidate; the application core comes from
# the baseline tree. This avoids copying a modified core into the comparison.
if(PROJECT_NAME STREQUAL "AntCut" AND NOT TARGET timeline_gap_studio_bench)
    add_executable(timeline_gap_studio_bench EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_LIST_DIR}/../tests/timeline_gap_studio_bench.cpp")
    target_compile_features(timeline_gap_studio_bench PRIVATE cxx_std_20)
    target_link_libraries(timeline_gap_studio_bench PRIVATE antcore)
    # v0.8.8 lacks this direct include. The transitive header is absent on Qt 6.12.
    if(APPLE)
        set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/media/motiongraphics.cpp"
            APPEND PROPERTY COMPILE_OPTIONS "-include;QtCore/QElapsedTimer")
    endif()
endif()
