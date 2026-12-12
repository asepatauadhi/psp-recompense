// Copyright (c) 2012- PPSSPP Project.
// PSP Recompense — Authentic PlayStation 5 Game Launch Animation + Classic PSP PMF Support.

#pragma once

#include <memory>
#include <string>

#include "Common/File/Path.h"
#include "Common/Math/geom2d.h"

class UIContext;
class PMFVideoTexture;

class GameBootAnimation {
public:
	GameBootAnimation();
	~GameBootAnimation();

	// Whether any game boot animation mode (PS5 or Classic PMF) is available.
	static bool Available();

	// Starts the configured game launch animation for `gamePath`.
	bool Start(const Path &gamePath = Path());
	// Once a frame: advances animation and ends when complete.
	void Update();
	bool IsPlaying() const { return playing_; }
	// True during the final dissolve tail so the game can render live underneath!
	bool IsFadingOut() const { return ps5Mode_ && fadingOut_; }
	// Ends it early.
	void Stop();
	// Draws the PS5 full-screen game key-art launch splash or Classic PSP PMF.
	void Draw(UIContext &dc, const Bounds &screen);
	void DeviceLost();

private:
	void DrawPS5Launch(UIContext &dc);

	std::string file_;
	std::unique_ptr<PMFVideoTexture> video_;
	Path gamePath_;
	std::string gameTitle_;
	std::string gameId_;
	double startTime_ = 0.0;
	double duration_ = 0.0;
	bool playing_ = false;
	bool ps5Mode_ = false;
	bool fadingOut_ = false;
};
