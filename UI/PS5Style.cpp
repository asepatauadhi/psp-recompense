#include "UI/PS5Style.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <vector>

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/Render/DrawBuffer.h"
#include "Common/System/Display.h"
#include "Common/System/System.h"
#include "Common/TimeUtil.h"
#include "Common/UI/Context.h"
#include "Common/UI/UI.h"
#include "Common/UI/View.h"
#include "Core/Config.h"
#include "Core/X6881Optimizer.h"
#include "UI/Theme.h"

namespace PS5 {

// Colors are 0xAABBGGRR (ABGR) in PPSSPP's DrawBuffer!
static const Palette g_palettes[5] = {
	// 0: PS5 Obsidian Blue (Iconic PlayStation 5 default)
	{
		0xFF1A0D07, // bgTop: deep midnight sapphire (#070D1A)
		0xFF28150A, // bgBottom: cosmic deep blue (#0A1528)
		0xFFFF9A1A, // accent: luminous PlayStation Blue (#1A9AFF)
		0x66D17000, // accentSoft: PS blue glow
		0xCC28180E, // glassFill: frosted dark navy glass
		0x2EFFFFFF, // glassBorder: crisp white hairline
		0xFFFFFFFF, // focusRing: pure white PS5 focus
		0xFFE6C88A, // particleGold: PS5 warm bokeh champagne gold
		0xFFFFBA4D, // particleBlue: PS5 electric sky bokeh
	},
	// 1: PS5 Midnight OLED (Pure #000000 AMOLED Black for Infinix Hot 50 Pro)
	{
		0xFF000000, // bgTop: pure OLED black
		0xFF0A0502, // bgBottom: ultra-deep obsidian
		0xFFFFA020, // accent: vibrant PS5 cyan-blue
		0x55E87800,
		0xD6160F0A,
		0x2CFFFFFF,
		0xFFFFFFFF,
		0xFFD9C088,
		0xFFFFB240,
	},
	// 2: PS5 30th Anniversary Classic (PlayStation 1 Titanium Grey)
	{
		0xFF292522, // bgTop: sleek PS1 slate grey
		0xFF3A342F, // bgBottom: warm titanium grey
		0xFFE8A04A, // accent: heritage PlayStation sky blue
		0x55A56F4A,
		0xD0322D28,
		0x38FFFFFF,
		0xFFFFFFFF,
		0xFFE8D8A0,
		0xFFF0B878,
	},
	// 3: PS5 Spider-Crimson (Obsidian + Crimson Glow)
	{
		0xFF0D060A, // bgTop: deep obsidian plum-black
		0xFF1C0A14, // bgBottom: dark crimson shadow
		0xFF422AE8, // accent: electric Spider crimson (#E82A42)
		0x66361AD4,
		0xD01A1018,
		0x2EFFFFFF,
		0xFFFFFFFF,
		0xFF8CA8FF,
		0xFF6648FF,
	},
	// 4: PS5 Stellar Gold (Royal Midnight + Warm Gold)
	{
		0xFF180C08, // bgTop: royal midnight
		0xFF26160D, // bgBottom: deep velvet indigo
		0xFF68C1E8, // accent: champagne stellar gold (#E8C168)
		0x6654A8D4,
		0xD0241812,
		0x32D8EEFF,
		0xFFCCEEFF,
		0xFF7AD2F8,
		0xFFFFC870,
	},
};

const Palette &GetPalette() {
	int idx = std::clamp(g_Config.iPS5AccentTheme, 0, 4);
	return g_palettes[idx];
}

void SyncUIRuntimeState() {
	UI::g_ps5SmoothMode = g_Config.iPS5UISmoothness;
	UI::g_ps5GlassEffects = g_Config.bPS5GlassEffects;
	UI::g_ps5UIHaptics = g_Config.bPS5UIHaptics;
	UI::g_ps5AccentABGR = GetPalette().accent;
}

void SyncThemeFromConfig() {
	static const char *themeNames[5] = {
		"PS5 Obsidian Blue",
		"PS5 Midnight OLED",
		"PS5 30th Anniversary",
		"PS5 Spider-Crimson",
		"PS5 Stellar Gold",
	};
	int idx = std::clamp(g_Config.iPS5AccentTheme, 0, 4);
	g_Config.sThemeName = themeNames[idx];
	SyncUIRuntimeState();
	UpdateTheme();
}

float EaseOutQuint(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	float inv = 1.0f - t;
	return 1.0f - inv * inv * inv * inv * inv;
}

float EaseOutExpo(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	return t >= 1.0f ? 1.0f : 1.0f - powf(2.0f, -10.0f * t);
}

float EaseInOutCubic(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	return t < 0.5f ? 4.0f * t * t * t : 1.0f - powf(-2.0f * t + 2.0f, 3.0f) * 0.5f;
}

float SmoothDamp(float current, float target, float speed, float dt) {
	if (dt <= 0.0f || speed <= 0.0f) {
		return target;
	}
	float factor = 1.0f - expf(-speed * std::min(dt, 0.05f));
	return current + (target - current) * factor;
}

struct BokehParticle {
	float x;      // 0..1 normalized
	float y;      // 0..1 normalized
	float speedY; // upward drift speed
	float driftX; // horizontal sway amplitude
	float phase;
	float radius;
	float depth;  // 0.3..1.0 parallax & alpha weight
	bool isGold;
};

static std::vector<BokehParticle> g_particles;

static void EnsureParticles() {
	if (!g_particles.empty()) {
		return;
	}
	g_particles.resize(62);
	uint32_t seed = 0x50533552u;
	auto nextF = [&seed]() -> float {
		seed = seed * 1664525u + 1013904223u;
		return (float)((seed >> 8) & 0xFFFFFFu) / (float)0x1000000u;
	};
	for (size_t i = 0; i < g_particles.size(); ++i) {
		auto &p = g_particles[i];
		p.x = nextF();
		p.y = nextF();
		p.depth = 0.30f + nextF() * 0.70f;
		p.speedY = (0.012f + nextF() * 0.026f) * p.depth;
		p.driftX = 0.008f + nextF() * 0.018f;
		p.phase = nextF() * 6.283185f;
		p.radius = 1.8f + nextF() * 4.2f * p.depth;
		p.isGold = (i % 3 != 0);
	}
}

void DrawAmbientBackground(UIContext &dc, double t, float alpha, Lin::Vec3 focus) {
	const Palette &pal = GetPalette();
	const Bounds bounds = dc.GetBounds();

	dc.Flush();
	dc.BeginNoTex();

	// 1. Deep PlayStation 5 cosmic vertical gradient canvas
	dc.Draw()->RectVGradient(bounds.x, bounds.y, bounds.x2(), bounds.y2(),
		colorAlpha(pal.bgTop, alpha), colorAlpha(pal.bgBottom, alpha));

	// 2. Subtle atmospheric PlayStation horizon glow across top-right & lower-center
	const float waveAlpha = alpha * (g_Config.iPS5AccentTheme == 1 ? 0.10f : 0.18f);
	const uint32_t ribbonCol = colorAlpha(pal.accent, waveAlpha);
	const uint32_t ribbonColSoft = colorAlpha(pal.accent, waveAlpha * 0.45f);

	const int steps = std::clamp((int)(bounds.w / 6.0f), 40, 200);
	const float stepW = bounds.w / (float)steps;
	const float pxShift = std::clamp(focus.x / std::max(bounds.w, 1.0f), 0.0f, 1.0f) * 0.35f;

	for (int n = 0; n < steps; ++n) {
		float x1 = bounds.x + n * stepW;
		float x2 = x1 + stepW + 0.5f;
		float u = (float)n / (float)steps;

		float y0 = bounds.y + bounds.h * (0.58f
			+ 0.065f * sinf((u + pxShift) * 5.2f + (float)t * 0.42f)
			+ 0.030f * sinf(u * 2.7f - (float)t * 0.28f));
		float y1 = bounds.y + bounds.h * (0.72f
			+ 0.055f * cosf((u - pxShift * 0.6f) * 4.4f + (float)t * 0.34f)
			+ 0.025f * sinf(u * 7.0f + (float)t * 0.22f));

		dc.Draw()->RectVGradient(x1, y0, x2, y0 + bounds.h * 0.28f, ribbonColSoft, 0x00000000);
		dc.Draw()->RectVGradient(x1, y0 - 2.0f, x2, y0, 0x00000000, ribbonCol);
		dc.Draw()->RectVGradient(x1, y1, x2, bounds.y2(), ribbonColSoft, 0x00000000);
	}

	// 3. Signature PlayStation 5 drifting warm-gold & electric-blue bokeh stardust particles
	if (g_Config.bPS5AmbientParticles) {
		EnsureParticles();
		for (const auto &p : g_particles) {
			float ny = fmodf(p.y - (float)t * p.speedY, 1.0f);
			if (ny < 0.0f) ny += 1.0f;
			float nx = p.x + sinf((float)t * 0.45f + p.phase) * p.driftX - pxShift * 0.04f * p.depth;
			if (nx < 0.0f) nx += 1.0f;
			if (nx > 1.0f) nx -= 1.0f;

			float twinkle = 0.42f + 0.58f * (0.5f + 0.5f * sinf((float)t * (1.2f + p.depth) + p.phase));
			// Fade smoothly near top and bottom edges
			float edgeFade = std::min(ny * 6.0f, (1.0f - ny) * 6.0f);
			edgeFade = std::clamp(edgeFade, 0.0f, 1.0f);

			float a = alpha * twinkle * edgeFade * p.depth * 0.52f;
			if (a <= 0.01f) continue;

			float cx = bounds.x + nx * bounds.w;
			float cy = bounds.y + ny * bounds.h;
			uint32_t baseCol = p.isGold ? pal.particleGold : pal.particleBlue;

			// Soft outer halo + crisp luminous core
			dc.Draw()->FillCircle(cx, cy, p.radius * 2.1f, 10, colorAlpha(baseCol, a * 0.28f));
			dc.Draw()->FillCircle(cx, cy, p.radius, 10, colorAlpha(baseCol, a));
		}
	}

	dc.Flush();
	dc.Begin();
}

void DrawGlassCard(UIContext &dc, const Bounds &bounds, float radius, float alpha, bool shadow) {
	const Palette &pal = GetPalette();
	if (shadow) {
		dc.DrawRectDropShadow(bounds, 14.0f, 0.55f * alpha, 0x000000);
	}
	dc.FillRoundRect(UI::Drawable(colorAlpha(pal.glassFill, alpha)), bounds, radius);
	if (g_Config.bPS5GlassEffects) {
		dc.Draw()->DrawRoundRect(bounds, radius, colorAlpha(pal.glassBorder, alpha), RoundRectStyle::OutlineThin, RoundCorners::All);
	}
}

void DrawFocusGlowRing(UIContext &dc, const Bounds &bounds, float radius, double t, float intensity) {
	if (intensity <= 0.01f) {
		return;
	}
	const Palette &pal = GetPalette();
	float pulse = 0.72f + 0.28f * sinf((float)t * 3.8f);
	float glowAlpha = std::clamp(intensity * pulse, 0.0f, 1.0f);

	// Soft PlayStation Blue outer aura + crisp pure-white PS5 inner ring
	if (g_Config.bPS5GlassEffects) {
		dc.DrawRectDropShadow(bounds.Expand(1.0f), 11.0f, 0.60f * glowAlpha, pal.accent & 0x00FFFFFF);
	}
	dc.Draw()->DrawRoundRect(bounds.Expand(1.5f), radius + 1.5f, colorAlpha(pal.focusRing, 0.96f * intensity), RoundRectStyle::OutlineThin, RoundCorners::All);
	dc.Draw()->DrawRoundRect(bounds.Expand(0.5f), radius + 0.5f, colorAlpha(pal.focusRing, 0.80f * glowAlpha), RoundRectStyle::OutlineThin, RoundCorners::All);
}

void DrawToggleSwitch(UIContext &dc, float rightX, float centerY, float animProgress, bool enabled, bool focused) {
	const Palette &pal = GetPalette();
	animProgress = std::clamp(animProgress, 0.0f, 1.0f);

	const float trackW = 50.0f;
	const float trackH = 28.0f;
	const float trackX = rightX - trackW;
	const float trackY = centerY - trackH * 0.5f;
	const Bounds trackBounds(trackX, trackY, trackW, trackH);

	const uint32_t offTrack = enabled ? 0xCC4A392E : 0x66382E26; // Muted slate charcoal
	const uint32_t onTrack = enabled ? pal.accent : colorAlpha(pal.accent, 0.45f);
	const uint32_t trackCol = colorBlend(offTrack, onTrack, animProgress);

	// Pill track
	dc.FillRoundRect(UI::Drawable(trackCol), trackBounds, trackH * 0.5f);
	dc.Draw()->DrawRoundRect(trackBounds, trackH * 0.5f,
		focused ? 0xDDFFFFFF : 0x3CFFFFFF, RoundRectStyle::OutlineThin, RoundCorners::All);

	// Smoothly sliding pure-white circular thumb
	const float pad = 3.5f;
	const float knobR = (trackH - pad * 2.0f) * 0.5f;
	const float knobStartX = trackX + pad + knobR;
	const float knobEndX = trackX + trackW - pad - knobR;
	const float knobX = knobStartX + (knobEndX - knobStartX) * animProgress;

	dc.Flush();
	dc.BeginNoTex();
	// Subtle shadow under knob
	dc.Draw()->FillCircle(knobX, centerY + 1.2f, knobR + 0.8f, 16, 0x44000000);
	uint32_t knobCol = enabled ? 0xFFFFFFFF : 0x99CCCCCC;
	dc.Draw()->FillCircle(knobX, centerY, knobR, 16, knobCol);
	dc.Flush();
	dc.Begin();
}

std::string GetFormattedClock() {
	std::time_t now = std::time(nullptr);
	std::tm localTm{};
#ifdef _WIN32
	localtime_s(&localTm, &now);
#else
	localtime_r(&now, &localTm);
#endif
	char buf[16];
	snprintf(buf, sizeof(buf), "%02d:%02d", localTm.tm_hour, localTm.tm_min);
	return std::string(buf);
}

void DrawTopStatusPill(UIContext &dc, const Bounds &bounds) {
	const Palette &pal = GetPalette();
	std::string clockStr = GetFormattedClock();

	std::string statusText;
	if (g_Config.bX6881PerfFixes) {
		statusText += "X6881  •  ";
	}
	if (System_GetPropertyBool(SYSPROP_CAN_READ_BATTERY_PERCENTAGE)) {
		int bat = System_GetPropertyInt(SYSPROP_BATTERY_PERCENTAGE);
		if (bat >= 0) {
			statusText += std::to_string(bat) + "%  •  ";
		}
	}
	statusText += clockStr;

	float tw = 0.0f, th = 0.0f;
	dc.MeasureText(dc.GetTheme().uiFontSmall, 1.0f, 1.0f, statusText, &tw, &th, 0);

	const float pillW = tw + 26.0f;
	const float pillH = 30.0f;
	const Bounds pill(bounds.x2() - pillW - 14.0f, bounds.y + 8.0f, pillW, pillH);

	dc.FillRoundRect(UI::Drawable(colorAlpha(pal.glassFill, 0.82f)), pill, pillH * 0.5f);
	dc.Draw()->DrawRoundRect(pill, pillH * 0.5f, 0x30FFFFFF, RoundRectStyle::OutlineThin, RoundCorners::All);
	dc.DrawText(dc.GetTheme().uiFontSmall, statusText, pill.centerX(), pill.centerY(), 0xF0FFFFFF, ALIGN_CENTER);
}

uint32_t GetTouchAccentColorABGR(int accentIdx) {
	switch (accentIdx) {
	case 0: return 0xFFFF9A1A; // PS5 Blue (#1A9AFF)
	case 1: return 0xFFFFFFFF; // Pure White
	case 2: return 0xFF8CE240; // Emerald (#40E28C)
	case 3: return 0xFF543AFF; // Crimson (#FF3A54)
	case 4: return 0xFF68C8F5; // Stellar Gold (#F5C868)
	case 5: return 0xFFFF68B8; // Cosmic Violet (#B868FF)
	case 6: return 0xFFF8E830; // Electric Cyan (#30E8F8)
	default: return 0xFFFF9A1A;
	}
}

}  // namespace PS5
