# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_executable(tests
    common/bit_field.cpp
    common/commit_wait.cpp
    common/log_budget.cpp
    common/overlay_figures.cpp
    common/thread_budget.cpp
    common/cityhash.cpp
    common/container_hash.cpp
    common/fibers.cpp
    common/sparse_large_vector.cpp
    common/host_memory.cpp
    common/page_filtered_range_set.cpp
    common/param_package.cpp
    common/policy.cpp
    common/policy_legacy_l4.h
    common/policy_session_peer.cpp
    common/policy_session_peer.h
    common/range_map.cpp
    common/ring_buffer.cpp
    common/scratch_buffer.cpp
    common/undefined_fix.cpp
    common/unique_function.cpp
    common/wall_clock.cpp
    core/core_timing.cpp
    core/timing_thread_stop.cpp
    core/service_stop.cpp
    core/read_trap_pages.cpp
    core/system_test_context.h
    core/hardware_audio_codec.cpp
    core/hardware_audio_codec_protocol.cpp
    core/audio_revision.cpp
    core/audio_sink_cleanup.cpp
    core/batch_decoder.cpp
    core/native_video_codec_name.cpp
    core/nx2_sysmix_ring.cpp
    core/nx2_debug_server.cpp
    core/vfs_file_limit.cpp
    core/address_arbiter_kernel.cpp
    core/address_arbiter_contract.cpp
    core/address_arbiter_wrappers.cpp
    core/address_space.cpp
    core/builtin_font.cpp
    core/applet_id.cpp
    core/program_metadata.cpp
    core/nup_container.cpp
    core/native_gpu_characteristics.cpp
    core/graphics_supervisor.cpp
    core/dynarmic_x64_codegen.cpp
    core/internal_network/network.cpp
    video_core/native_semaphore.cpp
    video_core/command_list_diag.cpp
    video_core/native_hmma.cpp
    video_core/native_mesh.cpp
    video_core/mesh_state.cpp
    video_core/mesh_draw.cpp
    video_core/mesh_stats.cpp
    video_core/hmma_spirv_interpreter.h
    video_core/native_interpolation.cpp
    video_core/fence_shutdown.cpp
    video_core/query_segments.cpp
    video_core/native_shader.cpp
    video_core/native_lowering/form_bits.cpp
    video_core/native_lowering/scratch_collision.cpp
    video_core/native_lowering/scratch_collision.h
    video_core/native_shader_captured.cpp
    video_core/native_shader_environment.h
    video_core/native_av1.cpp
    video_core/native_swizzle.cpp
    video_core/nvn_storage_descriptor.cpp
    video_core/global_address_tracking.cpp
    video_core/global_memory_opcodes.cpp
    video_core/shader_degradations.cpp
    video_core/image_overlap.cpp
    video_core/texture_entry_image.cpp
    video_core/indirect_reset.cpp
    video_core/pending_download.cpp
    video_core/memory_tracker.cpp
    video_core/list_diag.cpp
    video_core/download_staging.cpp
    video_core/staging_invalidate.cpp
    video_core/composite_owner.cpp
    video_core/work_outcomes.cpp
    video_core/draw_end_outcomes.cpp
    video_core/fence_wait_stats.cpp
    video_core/frame_stats.cpp
    video_core/frame_stats_setting.cpp
    video_core/upload_reorder.cpp
    video_core/cbuf_array_read.cpp
    video_core/clear_cover.cpp
    video_core/discarded_ranges.cpp
    video_core/superseded_target.cpp
    video_core/collector_budget.cpp
    video_core/video_memory_census.cpp
    video_core/forced_wait_slice.cpp
    video_core/gpu_timestamp.cpp
    video_core/gpu_written_list.cpp
    video_core/gpu_written_list_indirect.cpp
    video_core/gpu_written_list_indirect_front.cpp
    video_core/gpu_written_pages.cpp
    video_core/gpu_written_registry.cpp
    video_core/diag_skip.cpp
    video_core/diag_ceiling.cpp
    video_core/feedback_barrier.cpp
    video_core/e2_samples_budget.cpp
    video_core/gpu_thread_placement.cpp
    video_core/draw_shortcuts.cpp
    video_core/ring_shortcuts.cpp
    video_core/quiet_pages.cpp
    video_core/page_ledger.cpp
    video_core/pipeline_key_registers.cpp
    video_core/held_write_answer.cpp
    video_core/health.cpp
    video_core/alias_cover.cpp
    video_core/depth_color_conversion.cpp
    video_core/register_write_stats.cpp
    video_core/front_method_class.cpp
    video_core/front_instance_loop.cpp
    video_core/compute_write_order.cpp
    video_core/native_acquire_fences.cpp
    video_core/read_downloads.cpp
    video_core/fence_rewrites.cpp
    video_core/download_lots.cpp
    video_core/submit_in_packet.cpp
    video_core/read_traps.cpp
    video_core/pipeline_cache_owner.cpp
    video_core/shader_build_stats.cpp
    video_core/draw_path_stats.cpp
    video_core/draw_sides.cpp
    video_core/draw_split.cpp
    video_core/macro_read_sim.cpp
    video_core/macro_read_md.cpp
    video_core/macro_effects.cpp
    video_core/macro_on_back.cpp
    video_core/buffer_commands.cpp
    video_core/render_thread.cpp
    video_core/session_lifecycle.cpp
    video_core/sync_requests.cpp
    video_core/render_view.cpp
    video_core/streamer_owner.cpp
    video_core/acquire_answer.cpp
    video_core/front_release_notes.cpp
    video_core/front_qmd.cpp
    video_core/qmd_read.cpp
    video_core/inline_upload_runs.cpp
    video_core/ring_publish.cpp
    video_core/oom_fallback.cpp
    video_core/pending_framebuffer_removals.cpp
    video_core/compute_entry_class.cpp
    video_core/front_sim_note.cpp
    video_core/gpu_wait_origins.cpp
    video_core/pipeline_cache_compaction.cpp
    video_core/descriptor_table.cpp
    video_core/view_descriptor_index.cpp
    video_core/framebuffer_view_index.cpp
    input_common/calibration_configuration_job.cpp
)

create_target_directory_groups(tests)

target_link_libraries(tests PRIVATE common core input_common video_core)
if (ARCHITECTURE_x86_64 OR ARCHITECTURE_arm64 OR ARCHITECTURE_riscv64 OR ARCHITECTURE_loongarch64)
    target_link_libraries(tests PRIVATE dynarmic::dynarmic)
endif()
target_link_libraries(tests PRIVATE ${PLATFORM_LIBRARIES} Catch2::Catch2WithMain Threads::Threads)
# core/nup_container.cpp hashes the containers it builds.
target_link_libraries(tests PRIVATE OpenSSL::Crypto)
# audio_core/opus tests include opus.h; core links audio_core PRIVATE, so the Opus include path is not inherited.
target_link_libraries(tests PRIVATE Opus::opus)
# O1g-B1: libdav1d and the VIC hardware configurations are required only when the AV1 package (ffmpeg-ci-av1) was selected.
if (FFmpeg_CI_AV1_PACKAGE)
    target_compile_definitions(tests PRIVATE VIBEDEN_TEST_REQUIRES_AV1_PACKAGE=1)
endif()
# TEST-B1: the GLSL emitter (shader_recompiler/backend/glsl) is built only with ENABLE_OPENGL; its case is too.
if (ENABLE_OPENGL)
    target_compile_definitions(tests PRIVATE VIBEDEN_TEST_HAS_GLSL_BACKEND=1)
endif()

add_test(NAME tests COMMAND tests)

# native_shader.cpp holds more sections than the default COFF object allows (C1128 on MSVC).
if (MSVC)
    set_source_files_properties(video_core/native_shader.cpp PROPERTIES COMPILE_OPTIONS /bigobj)
endif()

# needed for vma
if (NOT MSVC)
    target_compile_options(tests PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-conversion>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-unused-variable>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-unused-parameter>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-missing-field-initializers>)
endif()
