# Inert unless explicitly included in the existing BUILD_TESTING / Qt Quick
# Test section of a reviewed integrated C-d-or-later + R5-or-later candidate.
# No default product or current registry change.
if(NOT TARGET antcore OR NOT TARGET Qt6::QuickTest OR NOT TARGET Qt6::Network OR NOT TARGET assistant)
    message(FATAL_ERROR "W62C fixture requires existing antcore, assistant and Qt Quick Test")
endif()
add_executable(normal_role_consent_native_ui "${CMAKE_CURRENT_LIST_DIR}/driver.cpp")
target_link_libraries(normal_role_consent_native_ui PRIVATE antcore Qt6::QuickTest Qt6::Network)
add_dependencies(normal_role_consent_native_ui assistant)
foreach(_w62c_case IN ITEMS positive reject-create reject-recognition)
    add_test(NAME normal_role_consent_native_ui_${_w62c_case}
        COMMAND normal_role_consent_native_ui -input "${CMAKE_CURRENT_LIST_DIR}")
    set_tests_properties(normal_role_consent_native_ui_${_w62c_case} PROPERTIES
        TIMEOUT 420 RUN_SERIAL TRUE
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;ANTCUT_W62C_QML_FIXTURE_CASE=${_w62c_case}")
endforeach()
