# Desktop simulator: the same UI code (deck_ui, deck_core, apps) on SDL2,
# with a fake hardware layer (hal_sim.c). Also renders headless screenshots.
#
#   cmake -S sim -B sim/build && cmake --build sim/build -j
#   sim/build/deck_sim                      # window: mouse = touch, keyboard = Tab5 keyboard
#   sim/build/deck_sim --headless --shot 2500:shots/home.ppm
cmake_minimum_required(VERSION 3.16)
project(deck_sim C)
set(CMAKE_C_STANDARD 11)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Reuse the LVGL the firmware build downloaded (same version), otherwise fetch it.
set(LVGL_DIR "${ROOT}/managed_components/lvgl__lvgl" CACHE PATH "LVGL source tree")
if(NOT EXISTS "${LVGL_DIR}/lvgl.h")
    include(FetchContent)
    FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git GIT_TAG v9.5.0 GIT_SHALLOW TRUE)
    FetchContent_Populate(lvgl)
    set(LVGL_DIR "${lvgl_SOURCE_DIR}")
endif()

find_package(SDL2 REQUIRED)

# cJSON comes from ESP-IDF (components/json) so the sim parses exactly like the device.
set(IDF_DIR "$ENV{IDF_PATH}")
if(NOT IDF_DIR)
    set(IDF_DIR "$ENV{HOME}/esp/esp-idf")
endif()
set(CJSON_DIR "${IDF_DIR}/components/json/cJSON" CACHE PATH "cJSON source")

# mbedTLS from the same tree, for the sync crypto (AES-GCM, PBKDF2, SHA-256),
# so the sim decrypts exactly like the device. Built as a plain library.
set(MBEDTLS_DIR "${IDF_DIR}/components/mbedtls/mbedtls" CACHE PATH "mbedTLS source")
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
add_subdirectory(${MBEDTLS_DIR} mbedtls EXCLUDE_FROM_ALL)
add_library(cjson STATIC ${CJSON_DIR}/cJSON.c)
target_include_directories(cjson PUBLIC ${CJSON_DIR})

file(GLOB_RECURSE LVGL_SRCS "${LVGL_DIR}/src/*.c")
add_library(lvgl STATIC ${LVGL_SRCS})
target_include_directories(lvgl PUBLIC "${LVGL_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
target_link_libraries(lvgl PUBLIC SDL2::SDL2 m) # libm: implicit on macOS, explicit on Linux
target_compile_options(lvgl PRIVATE -w)

# The portable RF Sentinel core and its unit tests, from the rf-sentinel submodule.
if(NOT EXISTS "${ROOT}/external/rf-sentinel/sentinel_core/CMakeLists.txt")
    message(FATAL_ERROR "external/rf-sentinel is empty: run git submodule update --init")
endif()
enable_testing()
set(SENTINEL_CORE_TESTS ON)
add_subdirectory(${ROOT}/external/rf-sentinel/sentinel_core sentinel_core)

file(GLOB APP_SRCS "${ROOT}/apps/*/*.c")
list(FILTER APP_SRCS EXCLUDE REGEX "term_link_ssh\\.c$")   # device link; the sim uses term_link_pty.c
list(FILTER APP_SRCS EXCLUDE REGEX "term_chat_ollama\\.c$") # device chat; the sim uses term_chat_sim.c
file(GLOB VTERM_SRCS "${ROOT}/components/libvterm/src/*.c")
add_library(vterm STATIC ${VTERM_SRCS})
target_include_directories(vterm PUBLIC ${ROOT}/components/libvterm/include PRIVATE ${ROOT}/components/libvterm/src)
target_compile_options(vterm PRIVATE -w)
set_source_files_properties(${ROOT}/components/md4c/md4c.c PROPERTIES COMPILE_OPTIONS "-w;-DMD4C_USE_UTF8")
file(GLOB APP_DIRS LIST_DIRECTORIES true "${ROOT}/apps/*")

add_executable(deck_sim
    main.c
    hal_sim.c
    net_sim.c
    ${ROOT}/components/deck_net/net_tools.c
    ${ROOT}/components/deck_net/net_store.c
    sentinel_sim.c
    ${ROOT}/components/deck_sentinel/sentinel_store.c
    ${ROOT}/components/deck_sentinel/sentinel_drivelog.c
    ota_sim.c
    term_link_pty.c
    term_chat_sim.c
    ${ROOT}/components/deck_term/deck_term.c
    ${ROOT}/components/deck_ota/ota_version.c
    portal_sim.c
    aout_sim.c
    ${ROOT}/components/deck_audio/player.c
    ${ROOT}/components/deck_audio/id3.c
    ${ROOT}/components/minimp3/minimp3.c
    assets_sim.c
    ${ROOT}/components/deck_ui/deck_theme.c
    ${ROOT}/components/deck_ui/deck_widgets.c
    ${ROOT}/components/deck_ui/deck_fx.c
    ${ROOT}/components/deck_core/deck_app.c
    ${ROOT}/components/deck_core/deck_hint.c
    ${ROOT}/components/deck_core/deck_live.c
    ${ROOT}/components/deck_core/deck_home.c
    ${ROOT}/components/deck_core/deck_input.c
    ${ROOT}/components/deck_core/deck_shell.c
    ${ROOT}/components/deck_core/deck_update.c
    ${ROOT}/components/deck_core/deck_saver.c
    ${ROOT}/components/deck_core/deck_statusbar.c
    ${ROOT}/components/deck_core/deck_launcher.c
    ${ROOT}/components/deck_core/deck_boot.c
    ${ROOT}/components/deck_core/deck_stub.c
    ${ROOT}/components/deck_core/deck_modal.c
    ${ROOT}/components/deck_core/deck_notice.c
    ${ROOT}/components/deck_core/deck_wireless.c
    ${ROOT}/components/deck_core/deck_notice_rules.c
    ${ROOT}/components/deck_md/deck_md.c
    ${ROOT}/components/deck_sync/deck_sync.c
    ${ROOT}/components/deck_sync/ls_sync.c
    ${ROOT}/components/deck_sync/ls_couch.c
    ${ROOT}/components/deck_sync/ls_hash.c
    ${ROOT}/components/deck_sync/ls_crypto.c
    ${ROOT}/components/md4c/md4c.c
    ${APP_SRCS}
)
target_include_directories(deck_sim PRIVATE
    ${ROOT}/components/deck_hal/include
    ${ROOT}/components/deck_ui/include
    ${ROOT}/components/deck_core/include
    ${ROOT}/components/deck_md/include
    ${ROOT}/components/deck_net/include
    ${ROOT}/components/deck_sentinel/include
    ${ROOT}/components/deck_sentinel
    ${ROOT}/components/deck_ota/include
    ${ROOT}/components/deck_term/include
    ${ROOT}/components/deck_term
    ${ROOT}/components/deck_portal/include
    ${ROOT}/components/deck_audio/include
    ${ROOT}/components/deck_audio
    ${ROOT}/components/deck_sync/include
    ${ROOT}/components/minimp3
    ${ROOT}/components/md4c
    ${APP_DIRS}
)
target_link_libraries(deck_sim PRIVATE mbedcrypto)
target_compile_definitions(deck_sim PRIVATE
    DECK_ASSET_DIR="${ROOT}/assets/fonts"
    DECK_SIM_SDCARD="${CMAKE_CURRENT_SOURCE_DIR}/sdcard")
target_compile_options(deck_sim PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(deck_sim PRIVATE lvgl cjson vterm sentinel_core pthread m)
if(NOT APPLE)
    target_link_libraries(deck_sim PRIVATE util) # forkpty (macOS has it in libc)
endif()
set_source_files_properties(${ROOT}/components/minimp3/minimp3.c PROPERTIES COMPILE_OPTIONS "-w")

# Unit tests for the calculator engine (no LVGL).
add_executable(calc_test calc_test.c ${ROOT}/apps/app_calc/calc_engine.c)
target_include_directories(calc_test PRIVATE ${ROOT}/apps/app_calc)
target_compile_options(calc_test PRIVATE -Wall -Wextra)
target_link_libraries(calc_test PRIVATE m)
enable_testing()
add_test(NAME calc_engine COMMAND calc_test)

add_executable(net_store_test net_store_test.c ${ROOT}/components/deck_net/net_store.c)
target_include_directories(net_store_test PRIVATE ${ROOT}/components/deck_net/include ${ROOT}/components/deck_hal/include)
target_compile_options(net_store_test PRIVATE -Wall -Wextra)
add_test(NAME saved_wifi_networks COMMAND net_store_test)

add_executable(nettools_test nettools_test.c ${ROOT}/components/deck_net/net_tools.c)
target_include_directories(nettools_test PRIVATE ${ROOT}/components/deck_net/include ${ROOT}/components/deck_ui/include ${ROOT}/components/deck_hal/include)
target_link_libraries(nettools_test PRIVATE lvgl SDL2::SDL2 pthread)

add_executable(ls_test ls_test.c ${ROOT}/components/deck_sync/ls_hash.c ${ROOT}/components/deck_sync/ls_crypto.c)
target_include_directories(ls_test PRIVATE ${ROOT}/components/deck_sync/include)
target_link_libraries(ls_test PRIVATE mbedcrypto m)
add_test(NAME livesync_hash_crypto COMMAND ls_test)

add_executable(apps_test apps_test.c ${ROOT}/components/deck_core/deck_app.c ${ROOT}/components/deck_core/deck_hint.c ${ROOT}/components/deck_core/deck_home.c)
target_include_directories(apps_test PRIVATE ${ROOT}/components/deck_core/include ${ROOT}/components/deck_hal/include)
target_compile_options(apps_test PRIVATE -Wall -Wextra)
target_link_libraries(apps_test PRIVATE lvgl m)
add_test(NAME app_model COMMAND apps_test)

add_executable(store_test store_test.c ${ROOT}/components/deck_sentinel/sentinel_store.c)
target_include_directories(store_test PRIVATE ${ROOT}/components/deck_sentinel/include ${ROOT}/components/deck_hal/include)
target_compile_options(store_test PRIVATE -Wall -Wextra)
target_link_libraries(store_test PRIVATE sentinel_core)
add_test(NAME sentinel_store COMMAND store_test)

add_executable(drivelog_test drivelog_test.c ${ROOT}/components/deck_sentinel/sentinel_drivelog.c)
target_include_directories(drivelog_test PRIVATE ${ROOT}/components/deck_sentinel ${ROOT}/components/deck_sentinel/include ${ROOT}/components/deck_hal/include)
target_compile_options(drivelog_test PRIVATE -Wall -Wextra)
target_link_libraries(drivelog_test PRIVATE sentinel_core)
add_test(NAME sentinel_drivelog COMMAND drivelog_test)

add_executable(weather_test weather_test.c ${ROOT}/apps/app_weather/weather_data.c)
target_include_directories(weather_test PRIVATE ${ROOT}/apps/app_weather ${ROOT}/components/deck_ui/include)
target_compile_definitions(weather_test PRIVATE FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
target_link_libraries(weather_test PRIVATE cjson m)
add_test(NAME weather_data COMMAND weather_test)

# What each WIRELESS TOOLS choice registers and puts on the home grid, from
# the real sim/main.c (main/main.c mirrors it line for line).
add_test(NAME sim_list_net COMMAND deck_sim --headless --no-boot --list --set wireless=0)
set_tests_properties(sim_list_net PROPERTIES PASS_REGULAR_EXPRESSION
    "apps: term notes calc weather player files net sys\nhome: TERMINAL NOTES SETTINGS CALC FILES APPS\ngroup: WEATHER PLAYER \"NET TOOLS\"\n")
add_test(NAME sim_list_sentinel COMMAND deck_sim --headless --no-boot --list --set wireless=1)
set_tests_properties(sim_list_sentinel PROPERTIES PASS_REGULAR_EXPRESSION
    "apps: term notes calc weather player files sentinel sys\nhome: TERMINAL NOTES SETTINGS APPS FILES SENTINEL\ngroup: CALC WEATHER PLAYER\n")
add_test(NAME sim_list_net_off COMMAND deck_sim --headless --no-boot --list --set app_net=0)
set_tests_properties(sim_list_net_off PROPERTIES PASS_REGULAR_EXPRESSION
    "apps: term notes calc weather player files net sys\nhome: TERMINAL NOTES SETTINGS CALC FILES APPS\ngroup: WEATHER PLAYER \"NET TOOLS\" \\(off\\)\n")

add_executable(notice_test notice_test.c ${ROOT}/components/deck_core/deck_notice_rules.c)
target_include_directories(notice_test PRIVATE ${ROOT}/components/deck_core/include)
target_compile_options(notice_test PRIVATE -Wall -Wextra)
add_test(NAME notice_rules COMMAND notice_test)
