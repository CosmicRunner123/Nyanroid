cmake_minimum_required(VERSION 3.22)
project(Nyanroid LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

option(NYAN_BUILD_TOOLS "Build desktop command-line tools" ON)
option(NYAN_BUILD_RENDER "Build the OpenGL ES renderer" ON)
option(NYAN_BUILD_DESKTOP "Build the SDL3 desktop player" ON)

add_subdirectory(core)
if(NYAN_BUILD_RENDER)
  add_subdirectory(render)
endif()
if(NYAN_BUILD_DESKTOP AND NOT ANDROID)
  add_subdirectory(apps/desktop)
endif()

if(NYAN_BUILD_TOOLS)
  add_subdirectory(tools/nyan-cli)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(nyan_core_tests tests/core_tests.cpp)
  target_link_libraries(nyan_core_tests PRIVATE nyan_core)
  target_include_directories(nyan_core_tests PRIVATE third_party)  # stb_truetype (testCff2Font)
  add_test(NAME nyan_core_tests COMMAND nyan_core_tests)

  # White Album 2 (WA2) and the Diesel Engine, on made-up data.
  add_executable(nyan_wa2_tests tests/wa2_tests.cpp)
  target_link_libraries(nyan_wa2_tests PRIVATE nyan_core)
  add_test(NAME nyan_wa2_tests COMMAND nyan_wa2_tests)

  add_executable(nyan_diesel_tests tests/diesel_tests.cpp)
  target_include_directories(nyan_diesel_tests PRIVATE core/src)
  target_link_libraries(nyan_diesel_tests PRIVATE nyan_core)
  add_test(NAME nyan_diesel_tests COMMAND nyan_diesel_tests)

  # Innocent Grey (Flowers), on made-up data.
  add_executable(nyan_ig_tests tests/ig_tests.cpp)
  target_link_libraries(nyan_ig_tests PRIVATE nyan_core)
  add_test(NAME nyan_ig_tests COMMAND nyan_ig_tests)

  # Luca System, on made-up data: one file per area (tests/luca).
  add_executable(nyan_luca_tests tests/luca/main.cpp tests/luca/files_tests.cpp tests/luca/framework_tests.cpp
  tests/luca/images_tests.cpp tests/luca/saves_tests.cpp tests/luca/script_tests.cpp tests/luca/script_early_tests.cpp tests/luca/sound_tests.cpp tests/luca/saves_early_tests.cpp tests/luca/pages_early_tests.cpp tests/luca/text_tests.cpp tests/luca/textures_tests.cpp tests/luca/platform_tests.cpp tests/luca/early_text_tests.cpp tests/luca/early_window_tests.cpp tests/luca/extra_early_tests.cpp
    tests/luca/thumbnail_tests.cpp tests/luca/parts_tests.cpp tests/luca/text_object_tests.cpp
    tests/luca/slide_screen_tests.cpp tests/luca/options_page_tests.cpp tests/luca/scene_tasks_tests.cpp
    tests/luca/motion_tests.cpp tests/luca/image_tests.cpp tests/luca/image_update_tests.cpp
    tests/luca/image_draw_tests.cpp tests/luca/layer_tests.cpp tests/luca/item_select_tests.cpp
    tests/luca/items_layout_tests.cpp tests/luca/item_select_draw_tests.cpp
    tests/luca/context_tests.cpp
    tests/luca/own_pictures_tests.cpp
    tests/luca/ev_scroll_tests.cpp
    tests/luca/early_screen_tests.cpp
    tests/luca/manual_tests.cpp
    tests/luca/options_rows_tests.cpp
    tests/luca/shortcut_menu_tests.cpp
    tests/luca/select_win_tests.cpp
    tests/luca/message_look_tests.cpp
    tests/luca/title_specks_tests.cpp
    tests/luca/unread_games_tests.cpp
    tests/luca/title_text_tests.cpp
    tests/luca/voice_adjust_tests.cpp
    tests/luca/snow_kanon_tests.cpp
    tests/luca/litbus_effects_tests.cpp
    tests/luca/litbus_battle_tests.cpp
    tests/luca/litbus_match_tests.cpp
    tests/luca/litbus_maze_tests.cpp
    tests/luca/litbus_guns_tests.cpp
    tests/luca/litbus_practice_tests.cpp
    tests/luca/siglus_tests.cpp
    tests/luca/made_game.cpp tests/luca/game_story_tests.cpp tests/luca/game_task_tests.cpp tests/luca/game_script_tests.cpp tests/luca/game_choice_tests.cpp tests/luca/game_pages_tests.cpp tests/luca/game_play_tests.cpp tests/luca/game_custom_tests.cpp)
  target_link_libraries(nyan_luca_tests PRIVATE nyan_core)
  target_include_directories(nyan_luca_tests PRIVATE core/src)
  # In parts for ctest -j: what needs no whole engine, and the made-up game (made_game.hpp) played as some of the games.
  add_test(NAME nyan_luca_tests COMMAND nyan_luca_tests parts)
  add_test(NAME nyan_luca_gameStory_tests COMMAND nyan_luca_tests gameStory gameScript gameCustom)
  add_test(NAME nyan_luca_gameChoice_tests COMMAND nyan_luca_tests gameChoice)
  foreach(area gameTask gamePages gamePlay)
    add_test(NAME nyan_luca_${area}_tests_1 COMMAND nyan_luca_tests ${area} Kanon Cartagra Lunaria)
    add_test(NAME nyan_luca_${area}_tests_2 COMMAND nyan_luca_tests ${area} Air Loopers SummerPocketsRB)
    add_test(NAME nyan_luca_${area}_tests_3 COMMAND nyan_luca_tests ${area} LittleBusters)
  endforeach()
  # The display clock every engine's session paces by (header only: no GPU).
  add_executable(nyan_pacing_tests tests/pacing_tests.cpp)
  target_include_directories(nyan_pacing_tests PRIVATE render/include)
  add_test(NAME nyan_pacing_tests COMMAND nyan_pacing_tests)

  # The renderer's message layout, on made-up text: an OpenGL ES context from SDL's offscreen
  # driver (the desktop player's SDL); without one the tests are skipped.
  if(TARGET nyan_render AND TARGET SDL3::SDL3-static)
    add_executable(nyan_render_tests tests/render_tests.cpp)
    target_link_libraries(nyan_render_tests PRIVATE nyan_render SDL3::SDL3-static ${CMAKE_DL_LIBS})
    target_include_directories(nyan_render_tests PRIVATE render/src)  # the Diesel renderer (testDieselBetween)
    add_test(NAME nyan_render_tests COMMAND nyan_render_tests)
    set_tests_properties(nyan_render_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen")

    # Luca System's drawing, on made-up pictures, with the same kind of context.
    add_executable(nyan_luca_render_tests tests/luca/render_main.cpp tests/luca/render_tests.cpp)
    target_link_libraries(nyan_luca_render_tests PRIVATE nyan_render SDL3::SDL3-static ${CMAKE_DL_LIBS})
    target_include_directories(nyan_luca_render_tests PRIVATE render/src/luca)
    add_test(NAME nyan_luca_render_tests COMMAND nyan_luca_render_tests)
    set_tests_properties(nyan_luca_render_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen")
    # The Diesel renderer, on made-up frames.
    add_executable(nyan_diesel_render_tests tests/diesel_render_tests.cpp)
    target_include_directories(nyan_diesel_render_tests PRIVATE render/src)
    target_link_libraries(nyan_diesel_render_tests PRIVATE nyan_render SDL3::SDL3-static ${CMAKE_DL_LIBS})
    add_test(NAME nyan_diesel_render_tests COMMAND nyan_diesel_render_tests)
    set_tests_properties(nyan_diesel_render_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=offscreen")
  endif()
endif()

# A companion folder of your own, git-ignored: tests and tools that need the games themselves.
if(EXISTS "${PROJECT_SOURCE_DIR}/private/CMakeLists.txt")
  add_subdirectory(private)
endif()
