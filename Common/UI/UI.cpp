// See header for documentation.

#include <cmath>
#include <cstring>

#include "Common/UI/UI.h"
#include "Common/UI/Context.h"
#include "Common/Render/DrawBuffer.h"

// TODO: UI should probably not own these.
DrawBuffer ui_draw2d;

namespace UI {
int g_ps5SmoothMode = 2;
bool g_ps5GlassEffects = true;
bool g_ps5UIHaptics = true;
uint32_t g_ps5AccentABGR = 0xFFFF9A1A;
}
