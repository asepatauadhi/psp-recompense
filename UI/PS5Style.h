#pragma once

#include <cstdint>
#include <string>

#include "Common/Math/geom2d.h"
#include "Common/Math/lin/vec3.h"

class UIContext;

namespace PS5 {

struct Palette {
	uint32_t bgTop;
	uint32_t bgBottom;
	uint32_t accent;       // Primary PS5 electric accent (ABGR)
	uint32_t accentSoft;   // Soft glow tint (ABGR)
	uint32_t glassFill;    // Translucent dark glass card (ABGR)
	uint32_t glassBorder;  // Subtle hairline 1px glass edge (ABGR)
	uint32_t focusRing;    // Signature crisp PS5 white focus ring (ABGR)
	uint32_t particleGold; // Ambient floating bokeh gold/accent
	uint32_t particleBlue; // Ambient floating bokeh cyan/blue
};

const Palette &GetPalette();
void SyncThemeFromConfig();
void SyncUIRuntimeState();

// Smooth PlayStation 5 easing curves (zero linear stiffness!)
float EaseOutQuint(float t);
float EaseOutExpo(float t);
float EaseInOutCubic(float t);
float SmoothDamp(float current, float target, float speed, float dt);

// Draws the signature PlayStation 5 cosmic atmospheric background + drifting bokeh stardust + silk ribbons.
void DrawAmbientBackground(UIContext &dc, double t, float alpha, Lin::Vec3 focus);

// Draws a frosted PlayStation 5 glass panel with subtle hairline border & optional drop shadow.
void DrawGlassCard(UIContext &dc, const Bounds &bounds, float radius, float alpha = 1.0f, bool shadow = true);

// Draws the iconic PlayStation 5 crisp white glowing focus ring with subtle breathing luminescence.
void DrawFocusGlowRing(UIContext &dc, const Bounds &bounds, float radius, double t, float intensity = 1.0f);

// Draws a smooth PlayStation 5 / iOS-style pill toggle switch (replacing legacy square checkboxes).
void DrawToggleSwitch(UIContext &dc, float rightX, float centerY, float animProgress, bool enabled, bool focused);

// Draws the PlayStation 5 top-right live status HUD (X6881 badge + Battery % + Clock).
void DrawTopStatusPill(UIContext &dc, const Bounds &bounds);

// Formats current local time HH:MM.
std::string GetFormattedClock();

// Helper to get user-selected touch accent color in ABGR.
uint32_t GetTouchAccentColorABGR(int accentIdx);

}  // namespace PS5
