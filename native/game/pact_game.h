#pragma once
#include "../pact_vertex.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct PactGame PactGame;
PactGame *pact_game_create(void);
void pact_game_configure(PactGame *game, const char *saveDirectoryUtf8, const char *systemLanguage);
// Enable only when a host has a verified public policy link to handle.
void pact_game_set_privacy_link_enabled(PactGame *game, bool enabled);
bool pact_game_take_privacy_link_request(PactGame *game);
void pact_game_configure_xr(PactGame *game, bool passthrough, bool opaque, bool gaze);
// Fit a 1280 x 800 arena into the safe window. On wider displays the side
// instruments share the normalized input surface. Geometry always uses the
// original 1280 x 800 projection, stretched by the host to this full layout.
void pact_game_set_display_size(PactGame *game, int safeWidth, int safeHeight);
bool pact_game_in_combat(const PactGame *game);
// User preference only. Audio focus loss ("audio-lost" / "audio-ready")
// is transient and must not change the stored settings.
bool pact_game_audio_requested(const PactGame *game);
bool pact_game_left_handed(const PactGame *game);
bool pact_game_is_button(PactGame *game, float u, float v);
// Accessible names and hit rectangles in display coordinates. Query on the game thread.
uint32_t pact_game_button_count(PactGame *game);
// Stable across label changes such as cooldowns, invalidated across actions or screens.
uint32_t pact_game_button_id(PactGame *game, uint32_t index);
// A selected card or trial boss stays selected while focus moves to confirmation.
bool pact_game_button_selected(PactGame *game, uint32_t index);
bool pact_game_button_focused(PactGame *game, uint32_t index);
bool pact_game_button(PactGame *game, uint32_t index, float *x, float *y, float *w, float *h, char *utf8,
                      uint32_t capacity);
bool pact_game_wants_room(const PactGame *game);
bool pact_game_wants_ui_gaze(const PactGame *game);
bool pact_game_uses_relative_hand(const PactGame *game);
bool pact_game_take_gaze_request(PactGame *game);
void pact_game_gaze_permission(PactGame *game, bool granted);
void pact_game_destroy(PactGame *game);
void pact_game_event(PactGame *game, const char *action, float x, float y);
void pact_game_update(PactGame *game, float seconds);
const PactVertex *pact_game_vertices(PactGame *game, uint32_t *count);
// Query after pact_game_vertices. This contiguous spatial landscape range
// may be rasterized separately by hosts that require explicit coplanar ordering.
void pact_game_spatial_backdrop_span(PactGame *game,uint32_t *start,uint32_t *count);
// Authored opaque 3D scenery/architecture span, separate from planar art.
void pact_game_spatial_relief_span(PactGame *game,uint32_t *start,uint32_t *count);
int pact_game_width(PactGame *game);
int pact_game_height(PactGame *game);
bool pact_game_wants_exit(const PactGame *game);
#ifdef __cplusplus
}
#endif
