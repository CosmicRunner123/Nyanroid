# nyan_core: platform-independent engine core shared by the desktop tools and the Android app.

find_package(ZLIB REQUIRED)

add_library(nyan_core STATIC
  src/common/engine.cpp
  src/common/phase_times.cpp
  src/common/error.cpp
  src/common/file_source.cpp
  src/common/sjis.cpp
  src/common/zlib_util.cpp
  src/common/xml.cpp
  src/audio/mixer.cpp
  src/media/mpeg_video.cpp
  src/media/ffmpeg_video.cpp
  src/media/audio_decoder.cpp
  src/cs2/blowfish.cpp
  src/cs2/mersenne_twister.cpp
  src/cs2/pe_resources.cpp
  src/cs2/vcodes.cpp
  src/cs2/kif_archive.cpp
  src/cs2/kif_seed_search.cpp
  src/cs2/asset_index.cpp
  src/cs2/hg_image.cpp
  src/cs2/cst_scene.cpp
  src/cs2/kcs_code.cpp
  src/cs2/dictionary.cpp
  src/cs2/scene_text.cpp
  src/cs2/text_ids.cpp
  src/cs2/expr.cpp
  src/cs2/message_text.cpp
  src/cs2/scene_player.cpp
  src/cs2/scene_ahead.cpp
  src/cs2/stage.cpp
  src/cs2/window_theme.cpp
  src/cs2/fes_script.cpp
  src/cs2/fes_ahead.cpp
  src/cs2/fes_runtime.cpp
  src/cs2/menus_ahead.cpp
  src/cs2/window_script.cpp
  src/cs2/game.cpp
  src/cs2/key_map.cpp
  src/cs2/save_data.cpp
  src/cs2/font_select.cpp
  src/cs2/anm.cpp
  src/cs2/kx2.cpp
  src/cs2/psb.cpp
  src/cs2/emote.cpp
  src/cs2/emote_profile.cpp
  src/cs2/emote_player.cpp
  src/cs2/emote_inertia.cpp
  src/cs2/particle.cpp
  src/cs2/cursor_image.cpp
  # White Album 2 (WA2)
  src/wa2/lzss.cpp
  src/wa2/kcap_archive.cpp
  src/wa2/lac_archive.cpp
  src/wa2/assets.cpp
  src/wa2/exe_info.cpp
  src/wa2/image.cpp
  src/wa2/script.cpp
  src/wa2/script_vm.cpp
  src/wa2/game.cpp
  src/wa2/natives_flow.cpp
  src/wa2/input.cpp
  src/wa2/system_data.cpp
  src/wa2/sound_out.cpp
  src/wa2/sound.cpp
  src/wa2/natives_sound.cpp
  src/wa2/subtitles.cpp
  src/wa2/gfx.cpp
  src/wa2/scene.cpp
  src/wa2/natives_scene.cpp
  src/wa2/text.cpp
  src/wa2/ani.cpp
  src/wa2/message.cpp
  src/wa2/natives_message.cpp
  src/wa2/effects.cpp
  src/wa2/natives_effects.cpp
  src/wa2/title.cpp
  src/wa2/save.cpp
  src/wa2/save_menu.cpp
  src/wa2/options.cpp
  src/wa2/music_room.cpp
  src/wa2/specials.cpp
  src/wa2/title_special.cpp
  src/wa2/voice_drama.cpp
  # Diesel Engine (Full Metal Daemon Muramasa, You and Me and Her)
  src/diesel/crypto.cpp
  src/diesel/npk_archive.cpp
  src/diesel/exe_info.cpp
  src/diesel/archives.cpp
  src/diesel/setting_ini.cpp
  src/diesel/image.cpp
  src/diesel/dds.cpp
  src/diesel/model.cpp
  src/diesel/natives_model.cpp
  src/diesel/natives_character.cpp
  src/diesel/model_morph.cpp
  src/diesel/natives_holomem.cpp
  src/diesel/game_data.cpp
  src/diesel/natives_table.cpp
  src/diesel/natives_n1.cpp
  src/diesel/bytecode.cpp
  src/diesel/script_host.cpp
  src/diesel/natives_globals.cpp
  src/diesel/action.cpp
  src/diesel/natives_action.cpp
  src/diesel/save_store.cpp
  src/diesel/natives_file.cpp
  src/diesel/natives_math.cpp
  src/diesel/input.cpp
  src/diesel/system_config.cpp
  src/diesel/natives_app.cpp
  src/diesel/natives_backlog.cpp
  src/diesel/natives_camera.cpp
  src/diesel/natives_scene.cpp
  src/diesel/natives_particle.cpp
  src/diesel/between.cpp
  src/diesel/particle.cpp
  src/diesel/smoke.cpp
  src/diesel/random.cpp
  src/diesel/text_tokenizer.cpp
  src/diesel/natives_text.cpp
  src/diesel/tween.cpp
  src/diesel/sprite.cpp
  src/diesel/spline.cpp
  src/diesel/split.cpp
  src/diesel/sprite_geometry.cpp
  src/diesel/model_shading.cpp
  src/diesel/font.cpp
  src/diesel/text_layout.cpp
  src/diesel/sound_player.cpp
  src/diesel/natives_sprite.cpp
  src/diesel/ogg_info.cpp
  src/diesel/asf_info.cpp
  src/diesel/movie_clock.cpp
  src/diesel/movie_frames.cpp
  src/diesel/shake.cpp
  src/diesel/natives_sound.cpp
  src/diesel/natives_sampler.cpp
  src/diesel/natives_smoke.cpp
  src/diesel/natives_textobject.cpp
  src/diesel/natives_vmstate.cpp
  # Innocent Grey (the four Flowers games)
  src/ig/iga_archive.cpp
  src/ig/pe_image.cpp
  src/ig/game_files.cpp
  src/ig/image.cpp
  src/ig/script.cpp
  src/ig/game.cpp
  src/ig/smooth.cpp
  src/ig/interp_bytes.cpp
  src/ig/fault.cpp
  src/ig/globals.cpp
  src/ig/ops_flow.cpp
  src/ig/ops_text.cpp
  src/ig/ops_choice.cpp
  src/ig/ops_scene.cpp
  src/ig/ops_anim.cpp
  src/ig/ops_sound.cpp
  src/ig/ops_misc.cpp
  src/ig/font.cpp
  src/ig/fonts_wanted.cpp
  src/ig/save_store.cpp
  src/ig/screens.cpp
  src/ig/screen_boot.cpp
  src/ig/screen_saveload.cpp
  src/ig/save_data.cpp
  src/ig/screen_config.cpp
  src/ig/screen_backlog.cpp
  src/ig/screen_extras.cpp
  src/ig/screen_views.cpp
  src/ig/natives.cpp
  src/ig/natives_himorogi.cpp
  src/ig/natives_methods.cpp
  src/ig/natives_localiser.cpp
  src/ig/natives_fanpatch.cpp
  src/ig/host.cpp
  # Luca System (Kanon, AIR, LUNARiA, Cartagra, Summer Pockets, LOOPERS)
  src/luca/pak_archive.cpp
  src/luca/exe_image.cpp
  src/luca/exe_tables.cpp
  src/luca/game_files.cpp
  src/luca/params.cpp
  src/luca/lzw.cpp
  src/luca/cz_image.cpp
  src/luca/font_info.cpp
  src/luca/bgmovie.cpp
  src/luca/random.cpp
  src/luca/script_file.cpp
  src/luca/script_reach.cpp
  src/luca/script_ops.cpp
  src/luca/script_ops_litbus.cpp
  src/luca/battle_rules.cpp
  src/luca/battle_show.cpp
  src/luca/script_expression_early.cpp
  src/luca/script_vars.cpp
  src/luca/script_vm.cpp
  src/luca/text_tags.cpp
  src/luca/text_layout.cpp
  src/luca/text_fill_early.cpp
  src/luca/text_reveal_early.cpp
  src/luca/early_text_draw.cpp
  src/luca/text_layout_early.cpp
  src/luca/image_motion.cpp
  src/luca/motion_whole.cpp
  src/luca/layer_early.cpp
  src/luca/image_early.cpp
  src/luca/draw.cpp
  src/luca/ogg_tags.cpp
  src/luca/sound_player.cpp
  src/luca/save_stream.cpp
  src/luca/md5.cpp
  src/luca/save_info.cpp
  src/luca/save_file.cpp
  src/luca/config_file.cpp
  src/luca/system_cnf.cpp
  src/luca/config_early.cpp
  src/luca/system_data.cpp
  src/luca/fiber.cpp
  src/luca/frame_clock.cpp
  src/luca/input.cpp
  src/luca/input_early.cpp
  src/luca/task.cpp
  src/luca/litbus_match_rules.cpp
  src/luca/loader.cpp
  src/luca/texture_store.cpp
  src/luca/webm_packets.cpp
  src/luca/moving_pictures.cpp
  src/luca/render_picture.cpp
  src/luca/picture_effects.cpp
  src/luca/font_store.cpp
  src/luca/display_time.cpp
  src/luca/sound_output.cpp
  src/luca/movie_player.cpp
  src/luca/thumbnail.cpp
  src/luca/style.cpp
  src/luca/parts.cpp
  src/luca/text_object.cpp
  src/luca/guide_buttons.cpp

  src/luca/slide_screen.cpp
  src/luca/png_cache.cpp
  src/luca/options_page.cpp
  src/luca/spline.cpp
  src/luca/image.cpp
  src/luca/image_update.cpp
  src/luca/image_draw.cpp
  src/luca/image_draw_early.cpp
  src/luca/maze_view.cpp
  src/luca/own_pictures_litbus.cpp
  src/luca/litbus_practice_ball.cpp
  src/luca/litbus_practice_field.cpp
  src/luca/litbus_practice_lines.cpp
  src/luca/litbus_practice_menu.cpp
  src/luca/litbus_practice_notices.cpp
  src/luca/litbus_practice_page.cpp
  src/luca/litbus_practice_scene.cpp
  src/luca/litbus_practice_words.cpp
  src/luca/litbus_practice_batter.cpp
  src/luca/litbus_practice_players.cpp
  src/luca/litbus_practice_players1.cpp
  src/luca/litbus_practice_players2.cpp
  src/luca/litbus_practice_players3.cpp
  src/luca/litbus_practice_players4.cpp
  src/luca/image_layer.cpp
  src/luca/image_list.cpp
  src/luca/screen_records.cpp
  src/luca/item_select.cpp
  src/luca/item_select_main.cpp
  src/luca/item_select_layout.cpp
  src/luca/item_select_draw.cpp
  src/luca/tasks/early_extra.cpp
  src/luca/tasks/early_bgm_select.cpp
  src/luca/tasks/early_config_win.cpp src/luca/tasks/early_config_win_page.cpp
  src/luca/tasks/early_config_win_rows.cpp src/luca/tasks/early_gallery.cpp src/luca/tasks/early_keywords.cpp
  src/luca/tasks/early_music.cpp src/luca/tasks/early_status.cpp
  src/luca/battle_words.cpp
  src/luca/tasks/extra_base.cpp
  src/luca/tasks/back_to_title.cpp
  src/luca/tasks/log_voice.cpp
  src/luca/tasks/air_end_roll.cpp
  src/luca/tasks/air_event.cpp
  src/luca/tasks/air_timed_roll.cpp
  src/luca/tasks/archive_date.cpp
  src/luca/tasks/date_eye_catch.cpp
  src/luca/tasks/date_win.cpp
  src/luca/tasks/edit_box.cpp
  src/luca/tasks/eff_noise.cpp
  src/luca/tasks/harmonia_effects.cpp
  src/luca/tasks/kousai_effects.cpp
    src/luca/tasks/planet_effects.cpp
  src/luca/tasks/harmonia_end_roll.cpp
  src/luca/tasks/end_roll900.cpp
  src/luca/tasks/end_roll995.cpp
  src/luca/tasks/flash.cpp
  src/luca/tasks/fragment.cpp
  src/luca/tasks/image_linked.cpp
  src/luca/tasks/kanon_end_roll.cpp
  src/luca/tasks/line_noise.cpp
  src/luca/tasks/lunaria_end_roll.cpp
  src/luca/tasks/moji.cpp
  src/luca/tasks/moji000.cpp
  src/luca/tasks/litbus_dialogs.cpp
  src/luca/tasks/litbus_effect.cpp
  src/luca/tasks/litbus_guns.cpp
  src/luca/tasks/litbus_gun_clock.cpp
  src/luca/tasks/litbus_gun_duel.cpp
  src/luca/tasks/litbus_gun_range.cpp
  src/luca/tasks/litbus_gun_small.cpp
  src/luca/tasks/litbus_notices.cpp
  src/luca/tasks/litbus_layers.cpp
  src/luca/tasks/litbus_scenes.cpp
  src/luca/tasks/litbus_practice.cpp
  src/luca/tasks/litbus_practice_growth.cpp
  src/luca/tasks/litbus_rolls.cpp
  src/luca/tasks/litbus_shows.cpp
  src/luca/tasks/litbus_states.cpp
  src/luca/tasks/litbus_letters.cpp
  src/luca/tasks/litbus_battle_games.cpp
  src/luca/tasks/litbus_battle.cpp
  src/luca/tasks/litbus_battle_run.cpp
  src/luca/tasks/litbus_battle_draw.cpp
  src/luca/tasks/litbus_battle_pages.cpp
  src/luca/tasks/litbus_match.cpp
  src/luca/tasks/litbus_meeting.cpp
  src/luca/tasks/litbus_sculptures.cpp
  src/luca/tasks/litbus_swing.cpp
  src/luca/tasks/little_busters_games.cpp
  src/luca/tasks/litbus_maze.cpp
    src/luca/tasks/litbus_maze_shows.cpp
  src/luca/tasks/moji269.cpp
  src/luca/tasks/moji414.cpp
  src/luca/tasks/moji415.cpp
  src/luca/tasks/moji424.cpp
  src/luca/tasks/moji511.cpp
  src/luca/tasks/moji512.cpp
  src/luca/tasks/moji513.cpp
  src/luca/tasks/moji514.cpp
  src/luca/tasks/moji_parts.cpp
  src/luca/tasks/moji_text.cpp
  src/luca/tasks/particle.cpp
  src/luca/tasks/snow_cartagra.cpp
  src/luca/tasks/snow_kanon.cpp
  src/luca/tasks/white_flash.cpp
  src/luca/siglus_particle.cpp
  src/luca/siglus_weather.cpp
  src/luca/tasks/extra_look_lunaria.cpp
  src/luca/tasks/extra_look_newer.cpp
  src/luca/tasks/music_newer.cpp
  src/luca/context.cpp
  src/luca/context_save.cpp
  src/luca/context_save_early.cpp
  src/luca/custom_moves_kousai.cpp
  src/luca/custom_moves_lunaria.cpp
  src/luca/custom_moves_lunaria2.cpp
  src/luca/engine.cpp
  src/luca/menu_voice.cpp
  src/luca/music_tracks.cpp
  src/luca/options_page_draw.cpp
  src/luca/options_page_rows.cpp
  src/luca/options_rows.cpp
  src/luca/options_rows_data.cpp
  src/luca/options_rows_data_newer.cpp
  src/luca/rumble.cpp
  src/luca/save_text.cpp
  src/luca/siglus_draw.cpp
  src/luca/skipping.cpp
  src/luca/stage.cpp
  src/luca/title_text.cpp
  src/luca/tasks/all_out.cpp
  src/luca/tasks/app.cpp
  src/luca/tasks/bgm_select.cpp
  src/luca/tasks/boot_logo.cpp
  src/luca/tasks/cg_gallery.cpp
  src/luca/tasks/cg_gallery_kousai.cpp
  src/luca/tasks/cg_gallery_planet.cpp
  src/luca/tasks/cg_gallery_pages.cpp
  src/luca/tasks/chapter_select.cpp
  src/luca/tasks/chapter_select_newer.cpp
  src/luca/tasks/clear_save.cpp
  src/luca/tasks/commands_flow.cpp
  src/luca/tasks/commands_flow2.cpp
  src/luca/tasks/commands_litbus.cpp
  src/luca/tasks/commands_scene.cpp
  src/luca/tasks/commands_scene_litbus.cpp
  src/luca/tasks/script_show_litbus.cpp
  src/luca/tasks/custom_select.cpp
  src/luca/tasks/dialog.cpp
  src/luca/tasks/dialog_early.cpp
  src/luca/tasks/dialog_glass.cpp
  src/luca/tasks/dialog_looks.cpp
  src/luca/tasks/dialog_texts.cpp
  src/luca/tasks/ending_list.cpp
  src/luca/tasks/ev_scroll.cpp
  src/luca/tasks/ev_scroll_early.cpp
  src/luca/tasks/exit.cpp
  src/luca/tasks/extra_base_look.cpp
  src/luca/tasks/extra_look.cpp
  src/luca/tasks/extra_look_cartagra.cpp
  src/luca/tasks/extra_look_list.cpp
  src/luca/tasks/language_indicator.cpp
  src/luca/tasks/language_list.cpp
  src/luca/tasks/manual.cpp
  src/luca/tasks/manual_help.cpp
  src/luca/tasks/manual_help_draw.cpp
  src/luca/tasks/message_buttons.cpp
  src/luca/tasks/message_log.cpp
  src/luca/tasks/message_log_lines.cpp
  src/luca/tasks/message_log_marked.cpp
  src/luca/tasks/message_log_wide.cpp
  src/luca/tasks/message_look.cpp
  src/luca/tasks/message_look_cartagra.cpp
  src/luca/tasks/message_look_early.cpp
  src/luca/tasks/message_look_common.cpp
  src/luca/tasks/message_look_kanon.cpp
  src/luca/tasks/message_look_kousai.cpp
  src/luca/tasks/message_look_newer.cpp
  src/luca/tasks/message_look_lunaria.cpp
  src/luca/tasks/message_look_loopers.cpp
  src/luca/tasks/early_message_log.cpp
  src/luca/tasks/early_message_win.cpp
  src/luca/tasks/early_message_win_main.cpp
  src/luca/tasks/early_select.cpp
  src/luca/tasks/early_select_win.cpp
  src/luca/tasks/message_win.cpp
  src/luca/tasks/message_win_draw.cpp
  src/luca/tasks/message_win_input.cpp
  src/luca/tasks/message_win_main2.cpp
  src/luca/tasks/message_win_show.cpp
  src/luca/tasks/message_win_text.cpp
  src/luca/tasks/movie.cpp
  src/luca/tasks/movies.cpp
  src/luca/tasks/music.cpp
  src/luca/tasks/options_menu.cpp
  src/luca/tasks/options_menu_cartagra.cpp
  src/luca/tasks/options_menu_lunaria.cpp
  src/luca/tasks/options_menu_newer.cpp
  src/luca/tasks/options_menu_pages.cpp
  src/luca/tasks/page_render.cpp
  src/luca/tasks/registry.cpp
  src/luca/tasks/run_marks.cpp
  src/luca/tasks/save_data_man.cpp
  src/luca/tasks/nine_cells.cpp
  src/luca/tasks/save_load.cpp
  src/luca/tasks/save_load_draw.cpp
  src/luca/tasks/save_load_early.cpp
  src/luca/tasks/save_load_glass.cpp
  src/luca/tasks/scenario_select.cpp
  src/luca/tasks/screen.cpp
  src/luca/tasks/screen_draw.cpp
  src/luca/tasks/screen_requests.cpp
    src/luca/tasks/screen_requests_litbus.cpp
  src/luca/tasks/script_ahead.cpp
  src/luca/tasks/script_ahead_litbus.cpp
  src/luca/tasks/script_frame.cpp
  src/luca/tasks/script_frame_litbus.cpp
  src/luca/tasks/script_loop.cpp
  src/luca/tasks/script_rules.cpp
  src/luca/tasks/script_show2.cpp
  src/luca/tasks/script_state.cpp
  src/luca/tasks/script_state2.cpp
  src/luca/tasks/select_win.cpp
  src/luca/tasks/shortcut_menu.cpp
  src/luca/tasks/start_effect.cpp
  src/luca/tasks/system_menu.cpp
  src/luca/tasks/text_sample.cpp
  src/luca/tasks/title_look.cpp
  src/luca/tasks/title_look_air.cpp
  src/luca/tasks/title_look_cartagra.cpp
  src/luca/tasks/title_look_data.cpp
  src/luca/tasks/title_look_harmonia.cpp
  src/luca/tasks/title_look_kousai.cpp
  src/luca/tasks/title_look_kanon.cpp
  src/luca/tasks/title_look_lunaria.cpp
  src/luca/tasks/title_look_planet.cpp
  src/luca/tasks/early_system_menu.cpp
  src/luca/tasks/early_title_lights.cpp
  src/luca/tasks/early_title_menu.cpp
  src/luca/tasks/title_menu.cpp
  src/luca/tasks/title_movie.cpp
  src/luca/tasks/title_specks.cpp
  src/luca/tasks/trophy.cpp
  src/luca/tasks/voice_adjust.cpp
  src/luca/tasks/mayohiga.cpp
  src/luca/tasks/picture_question.cpp
  src/luca/tasks/summer_date.cpp
  src/luca/tasks/summer_effects.cpp
  src/luca/tasks/unread_tasks.cpp
  src/luca/tasks/wall_paper_popup.cpp
  src/third_party_impl.cpp
)

target_include_directories(nyan_core
  PUBLIC include
  PRIVATE src ${PROJECT_SOURCE_DIR}/third_party)

target_link_libraries(nyan_core PUBLIC ZLIB::ZLIB)
find_package(Threads REQUIRED)  # luca/cz_image.cpp decodes big pictures on several threads
target_link_libraries(nyan_core PUBLIC Threads::Threads)
if(ANDROID)
  target_link_libraries(nyan_core PRIVATE log)  # PhaseTimes
endif()

# FFmpeg for Windows Media movies (cmake/ffmpeg.cmake: built from source, LGPL, static).
option(NYAN_WITH_FFMPEG "Build FFmpeg for movies" ON)
if(NYAN_WITH_FFMPEG)
  include(${PROJECT_SOURCE_DIR}/cmake/ffmpeg.cmake)
  target_link_libraries(nyan_core PRIVATE nyan_ffmpeg)
  set_source_files_properties(src/media/ffmpeg_video.cpp src/media/audio_decoder.cpp src/luca/movie_player.cpp PROPERTIES COMPILE_DEFINITIONS NYAN_HAVE_FFMPEG)
endif()
# Diesel Engine's vendored libraries (Squirrel 2.2.4, zstd's and libwebp's decoders): src/diesel/vendor.
include(src/diesel/vendor/vendor.cmake)
target_link_libraries(nyan_core PRIVATE nyan_diesel_vendor)
target_compile_features(nyan_core PUBLIC cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(nyan_core PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

# Diesel: the curves lifted from the exe and the random floats keep its float operations (no fused
# multiply-add).
set_source_files_properties(src/diesel/random.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
set_source_files_properties(src/diesel/action.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-Wno-unused-label;-Wno-unused-variable;-Wno-unused-but-set-variable")
# CatSystem2's particle plugins: the DLLs' SSE float operations, unfused (clang fuses multiply-adds
# on arm64 by default).
set_source_files_properties(src/cs2/particle.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# E-mote's meshes: every way of computing a point must give the same bits (its fast paths are tested
# against the plain one), which a fused multiply-add in only one of them breaks. -O3 for speed: with
# smooth motion the pose is made for every picture, and it is most of a character's cost.
set_source_files_properties(src/cs2/emote.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;$<$<NOT:$<CONFIG:Debug>>:-O3>")
# Innocent Grey's tweens and animated sprites: the Script.dlls' x87 double operations, unfused.
set_source_files_properties(src/ig/ops_anim.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# Luca System: the exes' SSE float operations, unfused, in every file.
get_target_property(NYAN_LUCA_SOURCES nyan_core SOURCES)
list(FILTER NYAN_LUCA_SOURCES INCLUDE REGEX "^src/luca/")
set_source_files_properties(${NYAN_LUCA_SOURCES} PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
# Its fibers change the stack by hand, which a hardware shadow stack does not allow.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i.86")
  set_source_files_properties(src/luca/fiber.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-fcf-protection=none")
endif()
# Vendored single-header libraries: don't hold them to our warning level.
set_source_files_properties(src/third_party_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")

# Diesel's reverb: XAudio2's own DSP when the private companion has its port (not publishable),
# else FAudio's re-implementation (src/diesel/faudio_reverb.inc).
set(NYAN_XAUDIO2_REVERB "${PROJECT_SOURCE_DIR}/private/diesel/xaudio2_reverb.inc")
if(EXISTS "${NYAN_XAUDIO2_REVERB}")
  set_property(SOURCE src/diesel/sound_player.cpp APPEND PROPERTY COMPILE_DEFINITIONS
               "NYAN_XAUDIO2_REVERB=\"${NYAN_XAUDIO2_REVERB}\"")
endif()
