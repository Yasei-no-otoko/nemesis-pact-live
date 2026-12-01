#pragma once
#include <stdint.h>

// Arena pixels, positive x right, y towards the pilot, z above the board.
// UI is painted on the table surface after the world geometry.
#define PACT_UI_Z (-4096.0f)
typedef struct PactVertex {
    float x, y, z;
    uint32_t rgba;
} PactVertex;
