#include "UI/TouchButtonRenderer.h"

#include <algorithm>
#include <cmath>

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/Render/DrawBuffer.h"
#include "Common/UI/Context.h"
#include "Common/UI/UI.h"
#include "Common/UI/View.h"
#include "Core/Config.h"
#include "UI/PS5Style.h"

namespace TouchRenderer {

const char *GetStyleShortName(int styleIdx) {
	switch (std::clamp(styleIdx, 0, 5)) {
	case 0: return "PS5 DualSense";
	case 1: return "PSP Crystal";
	case 2: return "Cyber Hex";
	case 3: return "Liquid Glass";
	case 4: return "Arcade Sanwa";
	case 5: return "Esports Pro";
	default: return "PS5 DualSense";
	}
}

ButtonKind ClassifyKind(ImageID bgImg) {
	if (bgImg == ImageID("I_SHOULDER") || bgImg == ImageID("I_SHOULDER_LINE")) {
		return ButtonKind::Shoulder;
	}
	if (bgImg == ImageID("I_RECT") || bgImg == ImageID("I_RECT_LINE")) {
		return ButtonKind::PillRect;
	}
	if (bgImg == ImageID("I_SQUARE_SHAPE") || bgImg == ImageID("I_SQUARE_SHAPE_LINE")) {
		return ButtonKind::CustomSquare;
	}
	return ButtonKind::FaceRound;
}

static uint32_t GetColoredSymbolRGB(ImageID glyph, int style, uint32_t accentRGB) {
	// Style 1 (PSP Crystal Colored) & Style 2 (Cyber Hex) & Style 4 (Arcade) feature iconic PlayStation 4-color face glyphs!
	if (style == 1 || style == 2 || style == 4) {
		if (glyph == ImageID("I_TRIANGLE")) return 0xA8E840; // Emerald green (ABGR -> B=A8 G=E8 R=40)
		if (glyph == ImageID("I_CIRCLE"))   return 0x6A6AFF; // Coral red (B=6A G=6A R=FF)
		if (glyph == ImageID("I_CROSS"))    return 0xFFB058; // Sky blue (B=FF G=B0 R=58)
		if (glyph == ImageID("I_SQUARE"))   return 0xB890F5; // Classic rose pink (B=B8 G=90 R=F5)
	}
	if (style == 5) {
		return accentRGB;
	}
	return 0xFFFFFF;
}

// Helper: draws an N-sided regular polygon (e.g. hexagon/octagon for Cyberpunk Hex Mecha!)
static void FillPolygon(DrawBuffer *db, float cx, float cy, float radius, int sides, float rotRad, uint32_t col) {
	if (sides < 3) return;
	for (int i = 0; i < sides; ++i) {
		float a0 = rotRad + (float)i * 6.2831853f / (float)sides;
		float a1 = rotRad + (float)(i + 1) * 6.2831853f / (float)sides;
		db->V(cx, cy, col, 0.0f, 0.0f);
		db->V(cx + cosf(a0) * radius, cy + sinf(a0) * radius, col, 0.0f, 0.0f);
		db->V(cx + cosf(a1) * radius, cy + sinf(a1) * radius, col, 0.0f, 0.0f);
	}
}

static void OutlinePolygon(DrawBuffer *db, float cx, float cy, float radius, float thickness, int sides, float rotRad, uint32_t col) {
	if (sides < 3) return;
	float rIn = std::max(1.0f, radius - thickness);
	for (int i = 0; i < sides; ++i) {
		float a0 = rotRad + (float)i * 6.2831853f / (float)sides;
		float a1 = rotRad + (float)(i + 1) * 6.2831853f / (float)sides;
		float ox0 = cx + cosf(a0) * radius, oy0 = cy + sinf(a0) * radius;
		float ox1 = cx + cosf(a1) * radius, oy1 = cy + sinf(a1) * radius;
		float ix0 = cx + cosf(a0) * rIn,    iy0 = cy + sinf(a0) * rIn;
		float ix1 = cx + cosf(a1) * rIn,    iy1 = cy + sinf(a1) * rIn;
		db->V(ox0, oy0, col, 0.0f, 0.0f);
		db->V(ox1, oy1, col, 0.0f, 0.0f);
		db->V(ix1, iy1, col, 0.0f, 0.0f);
		db->V(ox0, oy0, col, 0.0f, 0.0f);
		db->V(ix1, iy1, col, 0.0f, 0.0f);
		db->V(ix0, iy0, col, 0.0f, 0.0f);
	}
}

void DrawButton(UIContext &dc, const Bounds &bounds, ImageID bgImg, ImageID glyphImg,
	float scale, float glyphAngleDeg, bool flipH, bool isDown, float opacity) {
	if (opacity <= 0.005f) return;

	const int style = std::clamp(g_Config.iTouchButtonStyle, 0, 5);
	const float globalScale = std::clamp(g_Config.fTouchGlobalScale, 0.75f, 1.35f);
	const float effScale = scale * globalScale;
	const uint32_t accentABGR = PS5::GetTouchAccentColorABGR(g_Config.iTouchButtonAccent);
	const uint32_t accentRGB = accentABGR & 0x00FFFFFF;
	const bool glowOn = g_Config.bTouchButtonGlow;

	const ButtonKind kind = ClassifyKind(bgImg);
	const float cx = bounds.centerX();
	const float cy = bounds.centerY();
	const float baseW = bounds.w * globalScale;
	const float baseH = bounds.h * globalScale;
	const float pressScale = isDown ? (style == 4 ? 0.94f : 1.08f) : 1.0f;
	const float pressShiftY = (isDown && style == 4) ? 2.5f : 0.0f;
	const float effOp = std::min(1.0f, opacity * (isDown ? 1.38f : 1.0f));

	dc.Flush();

	if (kind == ButtonKind::Shoulder || kind == ButtonKind::PillRect) {
		float w = std::max(baseW * 0.96f, 44.0f * effScale) * pressScale;
		float h = (kind == ButtonKind::Shoulder ? std::max(baseH * 0.76f, 34.0f * effScale) : std::max(baseH * 0.68f, 24.0f * effScale)) * pressScale;
		Bounds pill = Bounds::FromCenterWH(cx, cy + pressShiftY, w, h);
		float rad = (style == 2) ? 4.0f : (style == 4 ? 8.0f : h * 0.5f);

		if (isDown && glowOn) {
			dc.DrawRectDropShadow(pill, 12.0f, 0.65f * effOp, accentRGB);
		}

		if (style == 0) {
			// PS5 DualSense sculpted ergonomic curved bumper capsule
			dc.FillRoundRect(UI::Drawable(colorAlpha(0x28180E, effOp * 0.72f)), pill, rad);
			Bounds sheen(pill.x + 5.0f, pill.y + 2.0f, std::max(4.0f, pill.w - 10.0f), std::max(3.0f, pill.h * 0.34f));
			dc.FillRoundRect(UI::Drawable(colorAlpha(0xFFFFFF, effOp * 0.14f)), sheen, sheen.h * 0.5f);
			dc.Draw()->DrawRoundRect(pill, rad, colorAlpha(isDown ? accentRGB : 0xFFFFFF, effOp * (isDown ? 0.95f : 0.48f)), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 1) {
			// PSP Crystal clear acrylic shoulder bar
			dc.FillRoundRect(UI::Drawable(colorAlpha(0x30241A, effOp * 0.56f)), pill, rad);
			dc.Draw()->DrawRoundRect(pill, rad, colorAlpha(0xFFFFFF, effOp * 0.78f), RoundRectStyle::OutlineThin, RoundCorners::All);
			dc.Draw()->DrawRoundRect(pill.Expand(-2.5f), std::max(2.0f, rad - 2.0f), colorAlpha(0xFFFFFF, effOp * 0.25f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 2) {
			// Cyberpunk angular tactical wing bar with glowing neon edge
			dc.FillRoundRect(UI::Drawable(colorAlpha(0x160C08, effOp * 0.80f)), pill, 4.0f);
			dc.Draw()->DrawRoundRect(pill, 4.0f, colorAlpha(accentRGB, effOp * (isDown ? 1.0f : 0.75f)), RoundRectStyle::OutlineThin, RoundCorners::All);
			Bounds bar(pill.x + 4.0f, pill.y + 3.0f, std::max(4.0f, pill.w - 8.0f), 2.5f);
			dc.FillRect(UI::Drawable(colorAlpha(accentRGB, effOp * 0.85f)), bar);
		} else if (style == 3) {
			// Liquid Glass Minimal frosted capsule
			dc.FillRoundRect(UI::Drawable(colorAlpha(0xFFFFFF, effOp * (isDown ? 0.32f : 0.16f))), pill, rad);
			dc.Draw()->DrawRoundRect(pill, rad, colorAlpha(0xFFFFFF, effOp * 0.45f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 4) {
			// Arcade Sanwa chunky bevelled push-bar
			dc.FillRoundRect(UI::Drawable(colorAlpha(0x181412, effOp * 0.88f)), pill.Expand(2.5f), rad + 2.0f);
			dc.FillRoundRect(UI::Drawable(colorAlpha(isDown ? accentRGB : 0x38322E, effOp * 0.82f)), pill, rad);
			dc.Draw()->DrawRoundRect(pill, rad, colorAlpha(0xFFFFFF, effOp * 0.60f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else {
			// Stealth Esports Outline
			if (isDown) {
				dc.FillRoundRect(UI::Drawable(colorAlpha(accentRGB, effOp * 0.30f)), pill, rad);
			}
			dc.Draw()->DrawRoundRect(pill, rad, colorAlpha(isDown ? accentRGB : 0xFFFFFF, effOp * 0.72f), RoundRectStyle::OutlineThin, RoundCorners::All);
		}
	} else {
		// Face Round / Custom Square buttons — 6 completely distinct physical shapes!
		const float r = std::max(std::min(baseW, baseH) * 0.46f, 22.0f * effScale) * pressScale;
		const float bcy = cy + pressShiftY;

		dc.BeginNoTex();
		if (style == 0) {
			// 0: PS5 DualSense 3D Acrylic Sphere + Glossy Top Dome Crescent + Electric Lightbar Bloom
			if (isDown && glowOn) {
				dc.Draw()->FillCircle(cx, bcy, r * 1.30f, 24, colorAlpha(accentRGB, effOp * 0.32f));
				dc.Draw()->Circle(cx, bcy, r * 1.12f, 2.2f, 24, 0.0f, colorAlpha(accentRGB, effOp * 0.85f), 1.0f);
			}
			dc.Draw()->FillCircle(cx, bcy + 2.0f, r + 1.5f, 24, colorAlpha(0x000000, effOp * 0.45f));
			dc.Draw()->FillCircle(cx, bcy, r, 24, colorAlpha(isDown ? 0x362012 : 0x22140C, effOp * 0.78f));
			// Top glossy acrylic crescent reflection (signature DualSense crystal button look!)
			dc.Draw()->FillCircle(cx, bcy - r * 0.28f, r * 0.62f, 20, colorAlpha(0xFFFFFF, effOp * (isDown ? 0.22f : 0.12f)));
			dc.Draw()->Circle(cx, bcy, r, 1.8f, 24, 0.0f, colorAlpha(isDown ? accentRGB : 0xFFFFFF, effOp * (isDown ? 0.98f : 0.50f)), 1.0f);
		} else if (style == 1) {
			// 1: Sony PSP Crystal Clear Dome + Dual Metallic Inner Bevel
			if (isDown && glowOn) {
				dc.Draw()->FillCircle(cx, bcy, r * 1.24f, 24, colorAlpha(GetColoredSymbolRGB(glyphImg, style, accentRGB), effOp * 0.35f));
			}
			dc.Draw()->FillCircle(cx, bcy, r, 24, colorAlpha(0x282018, effOp * 0.54f));
			dc.Draw()->FillCircle(cx, bcy - r * 0.22f, r * 0.56f, 20, colorAlpha(0xFFFFFF, effOp * 0.16f));
			dc.Draw()->Circle(cx, bcy, r, 2.2f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.80f), 1.0f);
			dc.Draw()->Circle(cx, bcy, r * 0.80f, 1.1f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.32f), 1.0f);
		} else if (style == 2) {
			// 2: Cyberpunk Hex / Octagonal Chamfered Sci-Fi Plate (COMPLETELY DIFFERENT GEOMETRY!)
			const float rot = 0.392699f; // 22.5 deg flat-top octagon
			if (isDown && glowOn) {
				FillPolygon(dc.Draw(), cx, bcy, r * 1.26f, 8, rot, colorAlpha(accentRGB, effOp * 0.32f));
			}
			FillPolygon(dc.Draw(), cx, bcy, r, 8, rot, colorAlpha(isDown ? 0x26140C : 0x160C08, effOp * 0.84f));
			OutlinePolygon(dc.Draw(), cx, bcy, r, 2.4f, 8, rot, colorAlpha(accentRGB, effOp * (isDown ? 1.0f : 0.82f)));
			OutlinePolygon(dc.Draw(), cx, bcy, r * 0.78f, 1.0f, 8, rot, colorAlpha(0xFFFFFF, effOp * 0.35f));
		} else if (style == 3) {
			// 3: Liquid Glass Minimal (Apple VisionOS floating frosted lens!)
			if (isDown) {
				dc.Draw()->FillCircle(cx, bcy, r * 1.22f, 24, colorAlpha(0xFFFFFF, effOp * 0.18f));
			}
			dc.Draw()->FillCircle(cx, bcy, r, 24, colorAlpha(0xFFFFFF, effOp * (isDown ? 0.34f : 0.15f)));
			dc.Draw()->Circle(cx, bcy, r, 1.4f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * (isDown ? 0.90f : 0.45f)), 1.0f);
		} else if (style == 4) {
			// 4: Arcade Sanwa Fightstick Pushbutton (Thick outer bezel + recessed colored plunger!)
			const uint32_t symCol = GetColoredSymbolRGB(glyphImg, style, accentRGB);
			dc.Draw()->FillCircle(cx, cy + 2.0f, r * 1.06f, 24, colorAlpha(0x000000, effOp * 0.65f));
			dc.Draw()->FillCircle(cx, cy, r * 1.04f, 24, colorAlpha(0x1E1A18, effOp * 0.92f));
			dc.Draw()->Circle(cx, cy, r * 1.04f, 2.0f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.42f), 1.0f);
			// Plunger disc shifts downward when pressed
			dc.Draw()->FillCircle(cx, bcy, r * 0.82f, 24, colorAlpha(isDown ? symCol : 0x38322E, effOp * 0.88f));
			dc.Draw()->Circle(cx, bcy, r * 0.82f, 1.8f, 24, 0.0f, colorAlpha(symCol, effOp * 0.85f), 1.0f);
		} else {
			// 5: Stealth Esports Outline (Ultra-thin zero-fill competitive rings!)
			if (isDown) {
				dc.Draw()->FillCircle(cx, bcy, r * 0.94f, 24, colorAlpha(accentRGB, effOp * 0.28f));
			}
			dc.Draw()->Circle(cx, bcy, r, 1.6f, 24, 0.0f, colorAlpha(isDown ? accentRGB : 0xFFFFFF, effOp * 0.78f), 1.0f);
			dc.Draw()->Circle(cx, bcy, r * 0.84f, 0.9f, 24, 0.0f, colorAlpha(isDown ? 0xFFFFFF : accentRGB, effOp * 0.40f), 1.0f);
		}
		dc.Flush();
		dc.Begin();
	}

	// Draw crisp centered button glyph icon on top of our custom procedural body!
	if (glyphImg.isValid()) {
		float gx = cx;
		float gy = cy + pressShiftY;
		float gScale = effScale * pressScale * (style == 4 ? 0.86f : 0.94f);
		if (glyphImg == ImageID("I_TRIANGLE"))
			gy -= 2.6f * gScale;
		if (glyphImg == ImageID("I_FAST_FORWARD_LINE"))
			gx += 2.0f * gScale;
		uint32_t glyphRGB = isDown && style == 4 ? 0x101010 : GetColoredSymbolRGB(glyphImg, style, accentRGB);
		dc.Draw()->DrawImageRotated(glyphImg, gx, gy, gScale, glyphAngleDeg * (3.14159265f / 180.0f),
			colorAlpha(glyphRGB, std::min(1.0f, effOp * 1.15f)), false);
	}
}

void DrawDpad(UIContext &dc, float cx, float cy, float radius, float scale, int downMask, float opacity) {
	if (opacity <= 0.005f) return;

	const int style = std::clamp(g_Config.iTouchButtonStyle, 0, 5);
	const float globalScale = std::clamp(g_Config.fTouchGlobalScale, 0.75f, 1.35f);
	const float effScale = scale * globalScale;
	const uint32_t accentRGB = PS5::GetTouchAccentColorABGR(g_Config.iTouchButtonAccent) & 0x00FFFFFF;
	const bool glowOn = g_Config.bTouchButtonGlow;

	static const float xoff[4] = { 1.0f, 0.0f, -1.0f, 0.0f };
	static const float yoff[4] = { 0.0f, 1.0f, 0.0f, -1.0f };

	dc.Flush();

	// Center pivot disc / gate ring (distinct per style!)
	dc.BeginNoTex();
	if (style == 0) {
		// PS5 DualSense recessed dark crystal hub
		dc.Draw()->FillCircle(cx, cy, radius * 0.34f, 18, colorAlpha(0x1C120B, opacity * 0.55f));
		dc.Draw()->Circle(cx, cy, radius * 1.42f, 1.2f, 32, 0.0f, colorAlpha(0xFFFFFF, opacity * 0.16f), 1.0f);
	} else if (style == 2) {
		// Cyberpunk octagonal reticle gate
		OutlinePolygon(dc.Draw(), cx, cy, radius * 1.45f, 1.6f, 8, 0.3927f, colorAlpha(accentRGB, opacity * 0.42f));
		FillPolygon(dc.Draw(), cx, cy, radius * 0.30f, 4, 0.7854f, colorAlpha(accentRGB, opacity * 0.35f));
	} else if (style == 4) {
		// Arcade circular restrictor gate
		dc.Draw()->FillCircle(cx, cy, radius * 1.44f, 32, colorAlpha(0x14100E, opacity * 0.58f));
		dc.Draw()->Circle(cx, cy, radius * 1.44f, 2.2f, 32, 0.0f, colorAlpha(0xFFFFFF, opacity * 0.40f), 1.0f);
	} else if (style == 3) {
		// Liquid Glass floating disc backdrop
		dc.Draw()->FillCircle(cx, cy, radius * 1.42f, 32, colorAlpha(0xFFFFFF, opacity * 0.10f));
		dc.Draw()->Circle(cx, cy, radius * 1.42f, 1.2f, 32, 0.0f, colorAlpha(0xFFFFFF, opacity * 0.30f), 1.0f);
	}
	dc.Flush();
	dc.Begin();

	for (int i = 0; i < 4; ++i) {
		const bool isDown = (downMask & (1 << i)) != 0;
		const bool horiz = (i == 0 || i == 2);
		const float armDist = radius * 0.86f;
		const float px = cx + xoff[i] * armDist;
		const float py = cy + yoff[i] * armDist;
		const float armLong = radius * (style == 1 ? 0.92f : 0.84f) * (isDown ? 1.06f : 1.0f);
		const float armShort = radius * (style == 2 ? 0.56f : 0.64f) * (isDown ? 1.06f : 1.0f);
		const float w = horiz ? armLong : armShort;
		const float h = horiz ? armShort : armLong;
		Bounds arm = Bounds::FromCenterWH(px, py, w, h);
		float rad = (style == 2) ? 4.0f : (style == 1 ? 7.0f : 12.0f);
		float effOp = std::min(1.0f, opacity * (isDown ? 1.38f : 1.0f));

		if (isDown && glowOn) {
			dc.DrawRectDropShadow(arm, 10.0f, 0.60f * effOp, accentRGB);
		}

		if (style == 0) {
			dc.FillRoundRect(UI::Drawable(colorAlpha(isDown ? accentRGB : 0x24160D, effOp * (isDown ? 0.75f : 0.72f))), arm, rad);
			dc.Draw()->DrawRoundRect(arm, rad, colorAlpha(isDown ? 0xFFFFFF : 0xFFFFFF, effOp * (isDown ? 0.95f : 0.45f)), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 1) {
			dc.FillRoundRect(UI::Drawable(colorAlpha(isDown ? accentRGB : 0x282018, effOp * 0.62f)), arm, rad);
			dc.Draw()->DrawRoundRect(arm, rad, colorAlpha(0xFFFFFF, effOp * 0.78f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 2) {
			dc.FillRoundRect(UI::Drawable(colorAlpha(isDown ? accentRGB : 0x160C08, effOp * 0.82f)), arm, 4.0f);
			dc.Draw()->DrawRoundRect(arm, 4.0f, colorAlpha(accentRGB, effOp * 0.92f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 3) {
			dc.FillRoundRect(UI::Drawable(colorAlpha(0xFFFFFF, effOp * (isDown ? 0.36f : 0.16f))), arm, rad);
			dc.Draw()->DrawRoundRect(arm, rad, colorAlpha(0xFFFFFF, effOp * 0.48f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else if (style == 4) {
			dc.FillRoundRect(UI::Drawable(colorAlpha(isDown ? accentRGB : 0x342E2A, effOp * 0.88f)), arm, 9.0f);
			dc.Draw()->DrawRoundRect(arm, 9.0f, colorAlpha(0xFFFFFF, effOp * 0.55f), RoundRectStyle::OutlineThin, RoundCorners::All);
		} else {
			if (isDown) dc.FillRoundRect(UI::Drawable(colorAlpha(accentRGB, effOp * 0.30f)), arm, rad);
			dc.Draw()->DrawRoundRect(arm, rad, colorAlpha(isDown ? accentRGB : 0xFFFFFF, effOp * 0.75f), RoundRectStyle::OutlineThin, RoundCorners::All);
		}

		// Crisp directional chevron arrow inside each D-Pad arm
		float angle = i * (3.14159265f * 0.5f) + 3.14159265f;
		dc.Draw()->DrawImageRotated(ImageID("I_ARROW"), px, py, effScale * 0.72f, angle,
			colorAlpha(0xFFFFFF, std::min(1.0f, effOp * 1.1f)), false);
	}
}

void DrawAnalogStick(UIContext &dc, float cx, float cy, float knobX, float knobY,
	float baseRadius, float headRadius, float scale, bool active, bool hideBg, float opacity) {
	if (opacity <= 0.005f) return;

	const int style = std::clamp(g_Config.iTouchButtonStyle, 0, 5);
	const float globalScale = std::clamp(g_Config.fTouchGlobalScale, 0.75f, 1.35f);
	const float bR = baseRadius * globalScale;
	const float hR = headRadius * globalScale * (active ? 1.07f : 1.0f);
	const uint32_t accentRGB = PS5::GetTouchAccentColorABGR(g_Config.iTouchButtonAccent) & 0x00FFFFFF;
	const float effOp = std::min(1.0f, opacity * (active ? 1.32f : 1.0f));

	dc.Flush();
	dc.BeginNoTex();

	// 1. Outer analog base socket
	if (!hideBg) {
		if (style == 2) {
			// Cyberpunk octagonal HUD socket + vector tether line to thumbstick!
			FillPolygon(dc.Draw(), cx, cy, bR, 8, 0.3927f, colorAlpha(0x140B08, effOp * 0.55f));
			OutlinePolygon(dc.Draw(), cx, cy, bR, 2.0f, 8, 0.3927f, colorAlpha(accentRGB, effOp * 0.70f));
		} else if (style == 5) {
			dc.Draw()->Circle(cx, cy, bR, 1.5f, 32, 0.0f, colorAlpha(active ? accentRGB : 0xFFFFFF, effOp * 0.55f), 1.0f);
		} else if (style == 3) {
			dc.Draw()->FillCircle(cx, cy, bR, 32, colorAlpha(0xFFFFFF, effOp * 0.11f));
			dc.Draw()->Circle(cx, cy, bR, 1.4f, 32, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.36f), 1.0f);
		} else {
			dc.Draw()->FillCircle(cx, cy, bR, 32, colorAlpha(0x1A110A, effOp * 0.45f));
			dc.Draw()->Circle(cx, cy, bR, 1.8f, 32, 0.0f, colorAlpha(active ? accentRGB : 0xFFFFFF, effOp * (active ? 0.85f : 0.36f)), 1.0f);
		}
	}

	// 2. Thumbstick Cap (distinct physical design per style!)
	if (active && g_Config.bTouchButtonGlow) {
		dc.Draw()->FillCircle(knobX, knobY, hR * 1.28f, 24, colorAlpha(accentRGB, effOp * 0.32f));
	}
	if (style == 0) {
		// PS5 DualSense concave thumbstick with textured outer grip rim & center dome
		dc.Draw()->FillCircle(knobX, knobY + 2.0f, hR, 24, colorAlpha(0x000000, effOp * 0.45f));
		dc.Draw()->FillCircle(knobX, knobY, hR, 24, colorAlpha(0x281910, effOp * 0.86f));
		dc.Draw()->Circle(knobX, knobY, hR, 2.2f, 24, 0.0f, colorAlpha(active ? accentRGB : 0xFFFFFF, effOp * 0.88f), 1.0f);
		dc.Draw()->FillCircle(knobX, knobY, hR * 0.56f, 20, colorAlpha(0x180F09, effOp * 0.85f));
		dc.Draw()->Circle(knobX, knobY, hR * 0.56f, 1.2f, 20, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.32f), 1.0f);
	} else if (style == 1) {
		// Sony PSP textured flat thumb nub with micro-grip rings
		dc.Draw()->FillCircle(knobX, knobY, hR, 24, colorAlpha(0x30261E, effOp * 0.82f));
		dc.Draw()->Circle(knobX, knobY, hR, 2.0f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.82f), 1.0f);
		dc.Draw()->Circle(knobX, knobY, hR * 0.65f, 1.2f, 20, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.45f), 1.0f);
		dc.Draw()->Circle(knobX, knobY, hR * 0.32f, 1.2f, 16, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.35f), 1.0f);
	} else if (style == 2) {
		// Cyberpunk glowing octagonal thumb-puck
		FillPolygon(dc.Draw(), knobX, knobY, hR, 8, 0.3927f, colorAlpha(0x1E100A, effOp * 0.90f));
		OutlinePolygon(dc.Draw(), knobX, knobY, hR, 2.4f, 8, 0.3927f, colorAlpha(accentRGB, effOp));
		dc.Draw()->FillCircle(knobX, knobY, hR * 0.25f, 14, colorAlpha(0xFFFFFF, effOp * 0.90f));
	} else if (style == 3) {
		// Liquid Glass floating orb
		dc.Draw()->FillCircle(knobX, knobY, hR, 24, colorAlpha(0xFFFFFF, effOp * (active ? 0.42f : 0.24f)));
		dc.Draw()->Circle(knobX, knobY, hR, 1.5f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.72f), 1.0f);
	} else if (style == 4) {
		// Arcade Sanwa ball-top joystick!
		dc.Draw()->FillCircle(knobX, knobY, hR * 1.04f, 24, colorAlpha(accentRGB, effOp * 0.92f));
		dc.Draw()->FillCircle(knobX - hR * 0.24f, knobY - hR * 0.24f, hR * 0.34f, 16, colorAlpha(0xFFFFFF, effOp * 0.50f));
		dc.Draw()->Circle(knobX, knobY, hR * 1.04f, 1.8f, 24, 0.0f, colorAlpha(0xFFFFFF, effOp * 0.65f), 1.0f);
	} else {
		// Stealth Esports precision ring
		if (active) dc.Draw()->FillCircle(knobX, knobY, hR * 0.9f, 20, colorAlpha(accentRGB, effOp * 0.28f));
		dc.Draw()->Circle(knobX, knobY, hR, 1.8f, 24, 0.0f, colorAlpha(active ? accentRGB : 0xFFFFFF, effOp * 0.85f), 1.0f);
		dc.Draw()->FillCircle(knobX, knobY, 3.0f, 10, colorAlpha(accentRGB, effOp * 0.9f));
	}

	dc.Flush();
	dc.Begin();
}

}  // namespace TouchRenderer
