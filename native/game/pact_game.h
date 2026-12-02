#pragma once
#include "../pact_vertex.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct PactGame PactGame;
PactGame *pact_game_create(void);
void pact_game_configure(PactGame *game, const char *saveDirectoryUtf8, const char *systemLanguage);
void pact_game_configure_xr(PactGame *game, bool passthrough, bool opaque, bool gaze);
bool pact_game_in_combat(const PactGame *game);
bool pact_game_is_button(PactGame *game, float u, float v);
bool pact_game_wants_room(const PactGame *game);
bool pact_game_wants_ui_gaze(const PactGame *game);
bool pact_game_uses_relative_hand(const PactGame *game);
bool pact_game_take_gaze_request(PactGame *game);
void pact_game_gaze_permission(PactGame *game, bool granted);
void pact_game_destroy(PactGame *game);
void pact_game_event(PactGame *game, const char *action, float x, float y);
void pact_game_update(PactGame *game, float seconds);
const PactVertex *pact_game_vertices(PactGame *game, uint32_t *count);
int pact_game_width(PactGame *game);
int pact_game_height(PactGame *game);
bool pact_game_wants_exit(const PactGame *game);
#ifdef __cplusplus
}
#endif
