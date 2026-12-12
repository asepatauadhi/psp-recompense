// Copyright (c) 2012- PPSSPP Project.
// PSP Recompense — Authentic PlayStation 5 Game Launch Splash Animation.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/File/FileUtil.h"
#include "Common/GPU/thin3d.h"
#include "Common/Log.h"
#include "Common/Render/DrawBuffer.h"
#include "Common/StringUtils.h"
#include "Common/TimeUtil.h"
#include "Common/UI/Context.h"
#include "Common/UI/Root.h"
#include "Common/UI/UI.h"
#include "Core/Config.h"
#include "Core/ConfigValues.h"
#include "Core/Util/PSARUnpack.h"
#include "Core/Util/VideoPlayer.h"
#include "UI/Background.h"
#include "UI/BackgroundAudio.h"
#include "UI/GameBootAnimation.h"
#include "UI/GameInfoCache.h"
#include "UI/MiscViews.h"
#include "UI/PS5Style.h"

static constexpr double MAX_DURATION_SECONDS = 10.0;
static const char *const GAMEBOOT_FILE = "vsh/resource/gameboot.pmf";

static Path GameBootPath() {
	return InstalledFirmwareFile(GAMEBOOT_FILE);
}

GameBootAnimation::GameBootAnimation() {}

GameBootAnimation::~GameBootAnimation() {
	Stop();
}

bool GameBootAnimation::Available() {
	const auto mode = (PS5LaunchAnimMode)g_Config.iPS5GameLaunchAnim;
	if (mode == PS5LaunchAnimMode::PS5_AUTHENTIC || mode == PS5LaunchAnimMode::PS5_FAST) {
		return true;
	}
	if (mode == PS5LaunchAnimMode::CLASSIC_PSP_PMF || g_Config.bGameBootAnimation) {
		return pmf_player_available() && InstalledFirmwareHasFile(GAMEBOOT_FILE);
	}
	return false;
}

bool GameBootAnimation::Start(const Path &gamePath) {
	Stop();
	gamePath_ = gamePath;
	fadingOut_ = false;
	ps5Mode_ = false;

	const auto mode = (PS5LaunchAnimMode)g_Config.iPS5GameLaunchAnim;
	if (mode == PS5LaunchAnimMode::PS5_AUTHENTIC || mode == PS5LaunchAnimMode::PS5_FAST) {
		ps5Mode_ = true;
		duration_ = (mode == PS5LaunchAnimMode::PS5_FAST) ? 1.15 : 2.15;

		// Pre-fetch game metadata (title, ICON0, PIC1) from GameInfoCache (typically already warm!).
		if (!gamePath_.empty() && g_gameInfoCache) {
			std::shared_ptr<GameInfo> info = g_gameInfoCache->GetInfo(nullptr, gamePath_, GameInfoFlags::PARAM_SFO | GameInfoFlags::ICON | GameInfoFlags::PIC1);
			if (info) {
				gameTitle_ = ReplaceAll(info->GetTitle(), "\n", " ");
				gameId_ = info->id;
			}
		}
		if (gameTitle_.empty() && !gamePath_.empty()) {
			gameTitle_ = gamePath_.GetFilename();
		}

		// Play authentic PS5 launch swell sound effect!
		if (g_Config.bEnableSound && g_Config.bPS5WelcomeChime) {
			Sample *launchSample = Sample::Load("sfx_ps5_launch.wav");
			if (launchSample) {
				SoundEffectMixer &sfx = g_BackgroundAudio.SFX();
				sfx.UpdateSample(UI::UISound::GAME_BOOT, launchSample);
				sfx.Play(UI::UISound::GAME_BOOT, Volume100ToMultiplier(g_Config.iUIVolume));
			}
		}

		INFO_LOG(Log::System, "PSP Recompense: Playing PlayStation 5 game launch animation (%.2f s) for '%s'", duration_, gameTitle_.c_str());
		startTime_ = time_now_d();
		playing_ = true;
		return true;
	}

	// Fallback: Classic PSP firmware gameboot.pmf
	if (!pmf_player_available() || !InstalledFirmwareHasFile(GAMEBOOT_FILE) || !File::ReadBinaryFileToString(GameBootPath(), &file_)) {
		return false;
	}
	video_ = std::make_unique<PMFVideoTexture>(file_);
	if (!video_->IsValid()) {
		WARN_LOG(Log::System, "Couldn't play %s", GameBootPath().c_str());
		video_.reset();
		return false;
	}

	duration_ = MAX_DURATION_SECONDS;
	std::vector<int16_t> pcm = pmf_decode_audio((const uint8_t *)file_.data(), file_.size());
	if (pcm.size() >= 4) {
		const int frames = (int)(pcm.size() / 2);
		duration_ = std::min(MAX_DURATION_SECONDS, frames / 44100.0);
		SoundEffectMixer &sfx = g_BackgroundAudio.SFX();
		sfx.UpdateSample(UI::UISound::GAME_BOOT, new Sample(pcm, 2, 44100));
		if (g_Config.bEnableSound) {
			sfx.Play(UI::UISound::GAME_BOOT, Volume100ToMultiplier(g_Config.iGameVolume));
		}
	}

	startTime_ = time_now_d();
	playing_ = true;
	return true;
}

void GameBootAnimation::Update() {
	if (!playing_) {
		return;
	}
	const double elapsed = time_now_d() - startTime_;
	if (ps5Mode_) {
		// Last 0.38s dissolves seamlessly over the live running game frame!
		fadingOut_ = (elapsed >= duration_ - 0.38);
		if (elapsed >= duration_) {
			Stop();
		}
		return;
	}
	if (elapsed >= duration_ || (video_ && video_->ReachedEnd())) {
		Stop();
	}
}

void GameBootAnimation::Stop() {
	if (playing_) {
		g_BackgroundAudio.SFX().Stop(UI::UISound::GAME_BOOT);
		g_BackgroundAudio.SFX().UnloadSample(UI::UISound::GAME_BOOT);
	}
	playing_ = false;
	ps5Mode_ = false;
	fadingOut_ = false;
	video_.reset();
	file_.clear();
}

void GameBootAnimation::DrawPS5Launch(UIContext &dc) {
	const double elapsed = std::max(0.0, time_now_d() - startTime_);
	const float totalDur = (float)std::max(duration_, 0.5);
	const float fadeOutDur = 0.38f;

	// Master envelope: crisp PS5 smooth entrance -> steady splash -> seamless dissolve into live gameplay
	float enterT = PS5::EaseOutQuint(std::clamp((float)(elapsed / 0.42), 0.0f, 1.0f));
	float exitT = 0.0f;
	if (elapsed > totalDur - fadeOutDur) {
		exitT = PS5::EaseInOutCubic(std::clamp((float)((elapsed - (totalDur - fadeOutDur)) / fadeOutDur), 0.0f, 1.0f));
	}
	const float masterAlpha = enterT * (1.0f - exitT);
	if (masterAlpha <= 0.004f) {
		return;
	}

	const Bounds screen = dc.GetBounds();
	const PS5::Palette &pal = PS5::GetPalette();

	// 1. Deep obsidian PS5 backdrop
	dc.Flush();
	dc.BeginNoTex();
	dc.Draw()->RectVGradient(screen.x, screen.y, screen.x2(), screen.y2(),
		colorAlpha(0xFF0A0603, masterAlpha), colorAlpha(0xFF140B06, masterAlpha));
	dc.Flush();
	dc.Begin();

	// 2. Full-bleed Game Key Art (PIC1.PNG) with slow iconic PS5 cinematic push-in (1.10 -> 1.00 -> 1.06 on exit)
	std::shared_ptr<GameInfo> ginfo;
	Draw::Texture *picTex = nullptr;
	Draw::Texture *iconTex = nullptr;
	if (!gamePath_.empty() && g_gameInfoCache) {
		ginfo = g_gameInfoCache->GetInfo(dc.GetDrawContext(), gamePath_, GameInfoFlags::PARAM_SFO | GameInfoFlags::PIC1 | GameInfoFlags::ICON);
		if (ginfo) {
			if (gameTitle_.empty()) {
				gameTitle_ = ReplaceAll(ginfo->GetTitle(), "\n", " ");
			}
			if (gameId_.empty()) {
				gameId_ = ginfo->id;
			}
			GameInfoTex *pic = ginfo->GetPIC1();
			if (pic && pic->texture) {
				picTex = pic->texture;
			}
			if (ginfo->Ready(GameInfoFlags::ICON) && ginfo->icon.texture) {
				iconTex = ginfo->icon.texture;
			}
		}
	}

	const float zoomProgress = PS5::EaseOutQuint(std::clamp((float)(elapsed / (totalDur - fadeOutDur)), 0.0f, 1.0f));
	const float bgScale = (1.11f - 0.11f * zoomProgress) + 0.07f * exitT;

	if (picTex) {
		float imgAspect = (float)picTex->Width() / std::max(1.0f, (float)picTex->Height());
		float scrAspect = screen.w / std::max(1.0f, screen.h);
		float drawW = screen.w;
		float drawH = screen.h;
		if (imgAspect > scrAspect) {
			drawW = screen.h * imgAspect;
		} else {
			drawH = screen.w / imgAspect;
		}
		drawW *= bgScale;
		drawH *= bgScale;
		Bounds artBounds = Bounds::FromCenterWH(screen.centerX(), screen.centerY(), drawW, drawH);

		dc.Flush();
		dc.GetDrawContext()->BindTexture(0, picTex);
		dc.Draw()->DrawTexRect(artBounds, 0.0f, 0.0f, 1.0f, 1.0f, whiteAlpha(masterAlpha * 0.92f));
		dc.Flush();
		dc.RebindTexture();
	} else {
		// No PIC1 artwork (e.g. homebrew): use lush PS5 cosmic stardust backdrop
		PS5::DrawAmbientBackground(dc, elapsed + 3.0, masterAlpha, Lin::Vec3(screen.centerX(), screen.centerY(), 1.0f));
	}

	// 3. Cinematic PS5 Vignette + Bottom Gradient Scrim + Diagonal Glass Light Sweep
	dc.Flush();
	dc.BeginNoTex();
	// Top soft vignette
	dc.Draw()->RectVGradient(screen.x, screen.y, screen.x2(), screen.y + screen.h * 0.30f,
		colorAlpha(0xCC060402, masterAlpha), 0x00000000);
	// Bottom deep PlayStation readability gradient
	dc.Draw()->RectVGradient(screen.x, screen.y + screen.h * 0.36f, screen.x2(), screen.y2(),
		0x00000000, colorAlpha(0xEE0A0603, masterAlpha));

	// Signature PS5 luminous glass light sweep gliding smoothly across the splash key-art
	float sweepPhase = std::clamp((float)((elapsed - 0.20) / 1.05), 0.0f, 1.0f);
	if (sweepPhase > 0.0f && sweepPhase < 1.0f) {
		float sweepEase = PS5::EaseInOutCubic(sweepPhase);
		float sweepCenter = screen.x - screen.w * 0.25f + screen.w * 1.50f * sweepEase;
		float sweepW = screen.w * 0.22f;
		float sweepAlpha = sinf(sweepPhase * 3.14159f) * 0.14f * masterAlpha;
		uint32_t sheenCol = colorAlpha(pal.accent, sweepAlpha);
		dc.Draw()->RectVGradient(sweepCenter - sweepW * 0.5f, screen.y, sweepCenter + sweepW * 0.5f, screen.y2(),
			0x00000000, sheenCol);
	}

	// Subtle rising golden/blue stardust motes
	if (g_Config.bPS5AmbientParticles) {
		for (int i = 0; i < 24; ++i) {
			float fi = (float)i;
			float px = fmodf(fi * 0.371f + 0.08f, 1.0f);
			float py = fmodf(1.1f - (float)elapsed * (0.09f + (i % 5) * 0.025f) + fi * 0.193f, 1.0f);
			if (py < 0.0f) py += 1.0f;
			float pAlpha = masterAlpha * 0.45f * (0.4f + 0.6f * sinf((float)elapsed * 3.0f + fi));
			uint32_t pCol = (i % 2 == 0) ? pal.particleGold : pal.particleBlue;
			float r = 1.6f + (i % 3) * 1.1f;
			dc.Draw()->FillCircle(screen.x + px * screen.w, screen.y + py * screen.h, r, 10, colorAlpha(pCol, pAlpha));
		}
	}
	dc.Flush();
	dc.Begin();

	// 4. Center-Lower Game Identity Lockup (Icon Card + Bold PS5 Title + Platform & X6881 Pill)
	float lockupReveal = PS5::EaseOutQuint(std::clamp((float)((elapsed - 0.12) / 0.48), 0.0f, 1.0f));
	float slideY = (1.0f - lockupReveal) * 26.0f - exitT * 18.0f;
	float lockupAlpha = lockupReveal * (1.0f - exitT);

	const float centerX = screen.centerX();
	const float lockupBaseY = screen.y + screen.h * 0.66f + slideY;

	if (iconTex) {
		float iw = 154.0f;
		float ih = 86.0f;
		float texAspect = (float)iconTex->Width() / std::max(1.0f, (float)iconTex->Height());
		if (texAspect > 0.5f && texAspect < 2.5f) {
			iw = ih * texAspect;
		}
		Bounds iconBounds = Bounds::FromCenterWH(centerX, lockupBaseY - 76.0f, iw, ih);

		// Frosted glass frame + glow around game icon
		dc.DrawRectDropShadow(iconBounds, 18.0f, 0.72f * lockupAlpha, 0x000000);
		dc.Flush();
		dc.GetDrawContext()->BindTexture(0, iconTex);
		dc.Draw()->DrawTexRect(iconBounds, 0.0f, 0.0f, 1.0f, 1.0f, whiteAlpha(lockupAlpha));
		dc.Flush();
		dc.RebindTexture();
		dc.Draw()->DrawRoundRect(iconBounds.Expand(2.0f), 10.0f, colorAlpha(0xFFFFFFFF, 0.65f * lockupAlpha), RoundRectStyle::OutlineThin, RoundCorners::All);
	}

	// Bold Game Title
	std::string displayTitle = gameTitle_.empty() ? "Starting Game..." : gameTitle_;
	dc.SetFontScale(1.18f, 1.18f);
	Bounds titleBounds(screen.x + 36.0f, lockupBaseY - 18.0f, screen.w - 72.0f, 44.0f);
	dc.DrawTextShadowRect(dc.GetTheme().uiFontBig, displayTitle, titleBounds, whiteAlpha(lockupAlpha), ALIGN_CENTER | FLAG_ELLIPSIZE_TEXT);
	dc.SetFontScale(1.0f, 1.0f);

	// PlayStation 5 Edition Subtitle Pill
	std::string badge = "ASEPSP  •  PLAYSTATION PORTABLE";
	if (g_Config.bX6881PerfFixes) {
		badge += "  •  X6881 BOOST";
	}
	if (g_Config.iUniversalFPSUnlock != (int)UniversalFPSUnlockMode::OFF) {
		badge += "  •  FPS UNLOCK";
	}
	dc.DrawTextShadow(dc.GetTheme().uiFontSmall, badge, centerX, lockupBaseY + 34.0f, colorAlpha(0xFFFFD8A8, lockupAlpha * 0.92f), ALIGN_CENTER);

	// 5. Iconic PlayStation 5 Animated Geometric Symbols (△ ○ × □) + Thin Shimmer Loading Bar at Bottom
	const float symY = screen.y2() - 62.0f;
	const float symSpacing = 28.0f;
	static const ImageID psSyms[4] = {
		ImageID("I_TRIANGLE"),
		ImageID("I_CIRCLE"),
		ImageID("I_CROSS"),
		ImageID("I_SQUARE"),
	};
	for (int i = 0; i < 4; ++i) {
		float wave = 0.5f + 0.5f * sinf((float)elapsed * 5.2f - i * 0.85f);
		float sAlpha = lockupAlpha * (0.35f + 0.65f * wave);
		float sScale = 0.42f + 0.08f * wave;
		float sx = centerX + (i - 1.5f) * symSpacing;
		uint32_t sCol = (i == 2) ? colorAlpha(pal.accent, sAlpha) : whiteAlpha(sAlpha);
		dc.Draw()->DrawImage(psSyms[i], sx, symY, sScale, sCol, ALIGN_CENTER);
	}

	// Ultra-thin sleek PlayStation 5 progress shimmer bar below symbols
	const float barW = std::min(260.0f, screen.w * 0.42f);
	const float barH = 3.5f;
	const Bounds barBg = Bounds::FromCenterWH(centerX, screen.y2() - 32.0f, barW, barH);
	float fillRatio = PS5::EaseOutQuint(std::clamp((float)(elapsed / (totalDur - fadeOutDur * 0.5f)), 0.0f, 1.0f));
	dc.FillRoundRect(UI::Drawable(colorAlpha(0x44FFFFFF, lockupAlpha)), barBg, barH * 0.5f);
	Bounds barFill(barBg.x, barBg.y, std::max(barH, barBg.w * fillRatio), barBg.h);
	dc.FillRoundRect(UI::Drawable(colorAlpha(pal.accent, lockupAlpha)), barFill, barH * 0.5f);

	dc.Flush();
}

void GameBootAnimation::Draw(UIContext &dc, const Bounds &screen) {
	if (!playing_) {
		return;
	}
	if (ps5Mode_) {
		DrawPS5Launch(dc);
		return;
	}
	if (!video_) {
		return;
	}
	dc.Flush();
	dc.RebindTexture();
	dc.FillRect(UI::Drawable(0xFF000000), dc.GetBounds());
	dc.Flush();
	video_->Update(dc.GetDrawContext(), time_now_d() - startTime_);
	video_->DrawFrame(dc, screen);
}

void GameBootAnimation::DeviceLost() {
	if (video_) {
		video_->DeviceLost();
	}
}
