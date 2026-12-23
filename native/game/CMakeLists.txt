add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../audio" "${CMAKE_CURRENT_BINARY_DIR}/audio")
add_library(pact_game STATIC pact_game.cpp art.cpp table_art.cpp xr_console.cpp locale.cpp checkpoint.cpp
                             pilot_profile.cpp simulation.cpp simulation_combat.cpp simulation_pilot.cpp)
target_link_libraries(pact_game PRIVATE pact_audio)
if(MSVC)
    target_compile_options(pact_game PRIVATE /utf-8)
endif()
target_include_directories(pact_game PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(pact_game PUBLIC cxx_std_17)
