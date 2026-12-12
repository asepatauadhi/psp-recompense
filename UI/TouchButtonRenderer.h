#pragma once

#include <cstdint>
#include "Common/Math/geom2d.h"
#include "Common/Render/TextureAtlas.h"

class UIContext;

namespace TouchRenderer {

enum class ButtonKind {
	FaceRound,
	Shoulder,
	PillRect,
	CustomSquare,
};

// Detects the semantic button shape from its legacy PPSSPP bg ImageID.
ButtonKind ClassifyKind(ImageID bgImg);

// Procedurally renders 6 radically distinct physical touch button designs:
// 0 = PS5 DualSense Dome (3D acrylic sphere + top glossy crescent + blue lightbar bloom)
// 1 = PSP Crystal Colored (Translucent Sony PSP crystal dome + metallic bevel + vivid 4-color symbols)
// 2 = Cyberpunk Hex Mecha (Octagonal chamfered sci-fi plate + glowing corner brackets)
// 3 = Liquid Glass Minimal (Apple VisionOS frosted capsule/disc + crisp hairline specular)
// 4 = Arcade Sanwa Fightstick (Thick dual-bezel concave pushbutton with tactile press-depth sink)
// 5 = Stealth Esports Outline (Ultra-clean zero-fill laser dual-ring for competitive visibility)
void DrawButton(UIContext &dc, const Bounds &bounds, ImageID bgImg, ImageID glyphImg,
	float scale, float glyphAngleDeg, bool flipH, bool isDown, float opacity);

// Procedurally renders 6 completely distinct D-Pad geometries!
// downMask bit 0 = Right, 1 = Down, 2 = Left, 3 = Up
void DrawDpad(UIContext &dc, float cx, float cy, float radius, float scale, int downMask, float opacity);

// Procedurally renders 6 completely distinct Analog Stick geometries!
void DrawAnalogStick(UIContext &dc, float cx, float cy, float knobX, float knobY,
	float baseRadius, float headRadius, float scale, bool active, bool hideBg, float opacity);

const char *GetStyleShortName(int styleIdx);

}  // namespace TouchRenderer
