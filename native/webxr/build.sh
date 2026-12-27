#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${WASI_SDK_PATH:?Install official wasi-sdk and set WASI_SDK_PATH}"
compiler="$WASI_SDK_PATH/bin/clang++"
"$compiler" -std=c++17 -fno-exceptions -O3 -DNDEBUG -mexec-model=reactor -msimd128 -I../game -I../audio \
  ../game/pact_game.cpp ../game/art.cpp ../game/table_art.cpp ../game/xr_console.cpp ../game/locale.cpp ../game/checkpoint.cpp ../game/pilot_profile.cpp ../game/simulation.cpp ../game/simulation_combat.cpp ../game/simulation_pilot.cpp \
  ../audio/audio.cpp ../audio/mixer.cpp \
  -Wl,--export=malloc -Wl,--export=free -Wl,--export=pact_web_audio \
  -Wl,--export=pact_game_create -Wl,--export=pact_game_configure -Wl,--export=pact_game_configure_xr \
  -Wl,--export=pact_game_in_combat -Wl,--export=pact_game_left_handed -Wl,--export=pact_game_button_count \
  -Wl,--export=pact_game_button_id -Wl,--export=pact_game_button -Wl,--export=pact_game_uses_relative_hand \
  -Wl,--export=pact_game_destroy -Wl,--export=pact_game_event -Wl,--export=pact_game_update \
  -Wl,--export=pact_game_vertices -Wl,--export=pact_game_wants_exit \
  -Wl,--strip-all -Wl,--max-memory=268435456 -Wl,-z,stack-size=2097152 -o pact.wasm
