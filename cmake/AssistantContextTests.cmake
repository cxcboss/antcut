# Build the host fixtures without requiring optional pilots or private media.
# Some test executables and UI journeys are available only on one platform.
add_custom_target(assistant_context_tests)
function(antcut_context_cases target)
    if(NOT TARGET ${target})
        return()
    endif()
    add_dependencies(assistant_context_tests ${target})
    foreach(case IN ITEMS ${target} ${ARGN})
        if(TEST ${case})
            set_property(TEST ${case} APPEND PROPERTY LABELS assistant-context)
        endif()
    endforeach()
endfunction()

foreach(target IN ITEMS
        video_understanding studio_flow recovery edit_test voice_settings effect_director home_workflow keyboard_flow
        projectroute_native projectroute_gain_flow home_batch_sibling_isolation_actual
        home_directory_batch_actual local_conversation_history_actual local_conversation_history_audio_actual
        legacy_prior_active_actual prior_directional_actual request_intent_historical_scope_actual
        whole_selected_style_retry whole_selected_style_scope legacy_compound_host_actual
        standard_compound_host_actual selected_style_audio_protection_unit provider_style_dimensions_unit
        native_visual_evidence_unit native_visual_evidence_actual scoped_commandless_repair_actual
        legacy_exact_scope_flow legacy_gain_scope_flow legacy_conjunct_scope_flow
        w22_undo_consistency w22_undo_host replay_order_test replay_store_test replay_batch_test
        replay_order_media tail_trim_test)
    antcut_context_cases(${target})
endforeach()
antcut_context_cases(chat_routing request_intent mimo_style_plan mimo_style_verify mimo_style_starter)
antcut_context_cases(scoped_binding_flow scoped_stale_read_queue_actual)
antcut_context_cases(w15_broad_style_scope_audit selected_style_audio_protection_actual selected_style_protected_peers_actual)
antcut_context_cases(project_interaction library_interaction)
antcut_context_cases(home_batch_style_actual home_delegate_export_guard_actual)
antcut_context_cases(home_scope_privacy_actual home_scope_analysis_child_actual)
antcut_context_cases(local_source_evidence_actual local_source_evidence_unit)
antcut_context_cases(transition_repair_flow transition_cut_boundaries transition_retry_negatives
    creative_no_additions legacy_no_additions)
antcut_context_cases(imported_music_flow imported_music_legacy_flow)
antcut_context_cases(provider_music_opaque_flow provider_music_opaque_legacy_flow)
antcut_context_cases(inspector_ui native_editor_journeys native_editor_scoped_journeys natural_conversation_presentation_ui)
