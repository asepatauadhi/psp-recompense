#include "UI/PS5HomeView.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/File/DirListing.h"
#include "Common/File/FileUtil.h"
#include "Common/Input/KeyCodes.h"
#include "Common/Render/DrawBuffer.h"
#include "Common/StringUtils.h"
#include "Common/System/Display.h"
#include "Common/System/System.h"
#include "Common/TimeUtil.h"
#include "Common/UI/Context.h"
#include "Common/UI/Root.h"
#include "Common/UI/ScreenManager.h"
#include "Common/UI/UI.h"
#include "Core/Config.h"
#include "Core/ConfigValues.h"
#include "Core/Loaders.h"
#include "Core/System.h"
#include "Core/Util/RecentFiles.h"
#include "Core/X6881Optimizer.h"
#include "UI/Background.h"
#include "UI/BackgroundAudio.h"
#include "UI/GameInfoCache.h"
#include "UI/PS5Style.h"

static bool IsBootableExt(const std::string &ext) {
	return ext == ".iso" || ext == ".cso" || ext == ".chd" || ext == ".pbp" || ext == ".elf" || ext == ".prx";
}

PS5HomeView::PS5HomeView(ScreenManager *screenManager, UI::LayoutParams *layoutParams)
	: UI::View(layoutParams), screenManager_(screenManager) {
	RefreshGames();
}

void PS5HomeView::RefreshGames() {
	hasStorageAccess_ = !System_GetPropertyBool(SYSPROP_SUPPORTS_PERMISSIONS) ||
		System_GetPermissionStatus(SYSTEM_PERMISSION_STORAGE) == PERMISSION_STATUS_GRANTED;

	Path prevSelected = SelectedGamePath();
	tiles_.clear();
	std::set<std::string> seen;

	auto addGame = [&](const Path &p, bool fav) {
		if (p.empty()) return;
		std::string key = p.ToString();
		if (seen.count(key)) return;
		seen.insert(key);
		TileEntry e;
		e.path = p;
		e.isFavorite = fav || X6881::IsFavoriteGame(key);
		tiles_.push_back(std::move(e));
	};

	// 1. Pinned Favorites first (like PS5 "Keep in Home"!)
	if (!g_Config.sFavoriteGames.empty()) {
		std::vector<std::string> favs;
		SplitString(g_Config.sFavoriteGames, '|', favs);
		for (const std::string &f : favs) {
			if (!f.empty() && File::Exists(Path(f))) {
				addGame(Path(f), true);
			}
		}
	}

	// 2. Recent Games next
	if (g_recentFiles.HasAny()) {
		for (const std::string &r : g_recentFiles.GetRecentFiles()) {
			addGame(Path(r), false);
		}
	}

	// 3. Scan configured Games folder + PSP/GAME folder so games appear IMMEDIATELY on PS5 Home!
	if (hasStorageAccess_) {
		auto scanDir = [&](const Path &dir) {
			if (dir.empty()) return;
			std::vector<File::FileInfo> files;
			File::GetFilesInDir(dir, &files);
			for (const auto &fi : files) {
				if (tiles_.size() >= 36) break;
				if (!fi.isDirectory) {
					std::string ext = fi.fullName.GetFileExtension();
					if (IsBootableExt(ext)) {
						addGame(fi.fullName, false);
					}
				} else {
					Path eboot = fi.fullName / "EBOOT.PBP";
					if (File::Exists(eboot)) {
						addGame(fi.fullName, false);
					}
				}
			}
		};
		if (!g_Config.currentDirectory.empty()) {
			scanDir(Path(g_Config.currentDirectory));
		}
		scanDir(GetSysDirectory(DIRECTORY_GAME));
	}

	// Final sleek "Game Library" tile (just like PS5's rightmost Game Library tile!)
	TileEntry libTile;
	libTile.isLibraryTile = true;
	tiles_.push_back(libTile);

	// Restore selection
	selectedIndex_ = 0;
	if (!prevSelected.empty()) {
		for (int i = 0; i < (int)tiles_.size(); ++i) {
			if (!tiles_[i].isLibraryTile && tiles_[i].path == prevSelected) {
				selectedIndex_ = i;
				break;
			}
		}
	}
	TriggerHeroChange();
}

void PS5HomeView::SelectByPath(const Path &path) {
	if (path.empty()) return;
	for (int i = 0; i < (int)tiles_.size(); ++i) {
		if (!tiles_[i].isLibraryTile && tiles_[i].path == path) {
			SetSelectedIndex(i, false);
			return;
		}
	}
}

Path PS5HomeView::SelectedGamePath() const {
	if (selectedIndex_ >= 0 && selectedIndex_ < (int)tiles_.size() && !tiles_[selectedIndex_].isLibraryTile) {
		return tiles_[selectedIndex_].path;
	}
	return Path();
}

void PS5HomeView::SetSelectedIndex(int idx, bool playSound) {
	if (tiles_.empty()) return;
	idx = std::clamp(idx, 0, (int)tiles_.size() - 1);
	if (idx == selectedIndex_) return;
	selectedIndex_ = idx;
	if (playSound) {
		UI::PlayUISound(UI::UISound::SELECT);
		if (g_Config.bPS5UIHaptics) {
			System_Vibrate(HAPTIC_VIRTUAL_KEY);
		}
	}
	TriggerHeroChange();
}

void PS5HomeView::TriggerHeroChange() {
	const double now = time_now_d();
	heroRevealTime_ = now;
	Path cur = SelectedGamePath();

	for (auto &bg : bgLayers_) {
		if (bg.endTime < 0.0) {
			bg.endTime = now;
		}
	}
	if (!cur.empty()) {
		bgLayers_.push_back({ cur, now, -1.0 });
		g_BackgroundAudio.SetGame(cur);
	} else {
		g_BackgroundAudio.SetGame(Path());
	}
	if (bgLayers_.size() > 4) {
		bgLayers_.erase(bgLayers_.begin());
	}
}

void PS5HomeView::Update() {
	UI::View::Update();
	const double now = time_now_d();
	float dt = (lastFrameTime_ > 0.0) ? std::clamp((float)(now - lastFrameTime_), 0.0f, 0.05f) : 0.016f;
	lastFrameTime_ = now;

	const float speed = (g_Config.iPS5UISmoothness == 0) ? 100.0f : (g_Config.iPS5UISmoothness == 2 ? 12.0f : 20.0f);
	for (int i = 0; i < (int)tiles_.size(); ++i) {
		float target = (i == selectedIndex_) ? 1.0f : 0.0f;
		tiles_[i].animScale = PS5::SmoothDamp(tiles_[i].animScale, target, speed, dt);
	}
	if (!draggingCarousel_) {
		scrollX_ = PS5::SmoothDamp(scrollX_, targetScrollX_, speed * 0.9f, dt);
	}
}

void PS5HomeView::ComputeLayout(const Bounds &b) {
	const bool portrait = b.h > b.w;
	const float padX = portrait ? 20.0f : 38.0f;
	const float topY = b.y + (portrait ? 18.0f : 14.0f);

	// 1. Top-Left PlayStation 5 Floating Tabs: Games | Library | Homebrew | Boost
	static const float tabWidths[4] = { 84.0f, 88.0f, 114.0f, 78.0f };
	float tx = b.x + padX;
	for (int i = 0; i < 4; ++i) {
		float w = portrait ? tabWidths[i] * 0.84f : tabWidths[i];
		topTabRects_[i] = Bounds(tx, topY, w, 38.0f);
		tx += w + (portrait ? 6.0f : 14.0f);
	}

	// 2. Top-Right Floating Circular Icons: Search, Load ISO, Settings, Profile/Credits
	const float iconSz = 38.0f;
	const float clockReserve = portrait ? 12.0f : 148.0f;
	float rx = b.x2() - padX - clockReserve - iconSz;
	for (int i = 3; i >= 0; --i) {
		topIconRects_[i] = Bounds(rx, topY, iconSz, iconSz);
		rx -= (iconSz + 10.0f);
	}

	// 3. PS5 Upper-Band Horizontal Game Carousel
	const float carY = topY + (portrait ? 66.0f : 56.0f);
	const float tileBaseW = portrait ? 102.0f : 114.0f;
	const float tileBaseH = portrait ? 64.0f : 70.0f;
	const float tileSelW = portrait ? 142.0f : 162.0f;
	const float tileSelH = portrait ? 88.0f : 100.0f;
	const float tileGap = 14.0f;

	carouselBounds_ = Bounds(b.x, carY - 12.0f, b.w, tileSelH + 34.0f);

	// Calculate target scroll so selected tile stays cleanly anchored near left-third (exact PS5 carousel!)
	float accumX = 0.0f;
	float selectedCenter = 0.0f;
	for (int i = 0; i < (int)tiles_.size(); ++i) {
		float t = tiles_[i].animScale;
		float w = tileBaseW + (tileSelW - tileBaseW) * t;
		if (i == selectedIndex_) {
			selectedCenter = accumX + w * 0.5f;
		}
		accumX += w + tileGap;
	}
	float totalW = std::max(0.0f, accumX - tileGap);
	float anchorX = b.w * (portrait ? 0.28f : 0.16f);
	float maxScroll = std::max(0.0f, totalW - (b.w - padX * 2.0f));
	targetScrollX_ = std::clamp(selectedCenter - anchorX, 0.0f, maxScroll);

	tileRects_.resize(tiles_.size());
	float curX = b.x + padX - scrollX_;
	for (int i = 0; i < (int)tiles_.size(); ++i) {
		float t = tiles_[i].animScale;
		float w = tileBaseW + (tileSelW - tileBaseW) * t;
		float h = tileBaseH + (tileSelH - tileBaseH) * t;
		// Top-aligned with gentle lift on focused tile (authentic PS5 strip alignment!)
		float y = carY + (tileSelH - h) * 0.18f;
		tileRects_[i] = Bounds(curX, y, w, h);
		curX += w + tileGap;
	}

	// 4. Bottom-Left PlayStation 5 Hero Stage Action Pills ([Play Game]  (•••)  (★)  [X6881 Boost])
	const float actionY = b.y2() - (portrait ? 96.0f : 86.0f);
	const float pillH = 50.0f;
	playBtnRect_ = Bounds(b.x + padX, actionY, portrait ? 186.0f : 216.0f, pillH);
	moreBtnRect_ = Bounds(playBtnRect_.x2() + 14.0f, actionY, pillH, pillH);
	favBtnRect_ = Bounds(moreBtnRect_.x2() + 12.0f, actionY, pillH, pillH);
	boostPillRect_ = Bounds(favBtnRect_.x2() + 14.0f, actionY + 4.0f, portrait ? 120.0f : 178.0f, pillH - 8.0f);
	permBtnRect_ = Bounds(b.x + padX, actionY, 270.0f, pillH);
}

void PS5HomeView::Draw(UIContext &dc) {
	const Bounds b = bounds_;
	const double now = time_now_d();
	const PS5::Palette &pal = PS5::GetPalette();
	const bool portrait = b.h > b.w;
	const float padX = portrait ? 20.0f : 38.0f;

	ComputeLayout(b);

	// 1. FULL-BLEED DYNAMIC PS5 GAME ARTWORK BACKDROP (PIC1.PNG) with slow Ken Burns zoom + crossfade!
	bool drewHeroArt = false;
	if (g_Config.bPS5HomeGameBackdrop && !bgLayers_.empty()) {
		constexpr float fadeDur = 0.42f;
		for (auto it = bgLayers_.begin(); it != bgLayers_.end(); ) {
			std::shared_ptr<GameInfo> gi = g_gameInfoCache->GetInfo(dc.GetDrawContext(), it->path, GameInfoFlags::PIC1);
			float age = (float)(now - std::max(it->startTime, gi ? gi->pic1.timeLoaded : it->startTime));
			float a = PS5::EaseOutQuint(std::clamp(age / fadeDur, 0.0f, 1.0f));
			if (it->endTime > 0.0) {
				float fadeOut = std::clamp((float)(now - it->endTime) / fadeDur, 0.0f, 1.0f);
				if (fadeOut >= 1.0f) {
					it = bgLayers_.erase(it);
					continue;
				}
				a *= (1.0f - fadeOut);
			}
			++it;
			if (!gi || !gi->pic1.texture) continue;

			// Slow Ken Burns drift (1.00 -> 1.04)
			float ken = 1.0f + 0.04f * std::min(1.0f, std::max(0.0f, age) / 14.0f);
			Draw::Texture *tex = gi->pic1.texture;
			float imgAsp = (float)tex->Width() / std::max(1.0f, (float)tex->Height());
			float scrAsp = b.w / std::max(1.0f, b.h);
			float dw = b.w, dh = b.h;
			if (imgAsp > scrAsp) dw = b.h * imgAsp;
			else dh = b.w / imgAsp;
			Bounds artRect = Bounds::FromCenterWH(b.centerX(), b.centerY(), dw * ken, dh * ken);

			dc.Flush();
			dc.GetDrawContext()->BindTexture(0, tex);
			dc.Draw()->DrawTexRect(artRect, 0.0f, 0.0f, 1.0f, 1.0f, whiteAlpha(a * 0.88f));
			dc.Flush();
			dc.RebindTexture();
			drewHeroArt = true;
		}
	}

	// Authentic PlayStation 5 dark atmospheric gradient scrim over hero artwork
	dc.Flush();
	dc.BeginNoTex();
	if (drewHeroArt) {
		// Top translucent shadow for status bar legibility
		dc.Draw()->RectVGradient(b.x, b.y, b.x2(), b.y + b.h * 0.34f, 0xBB100804, 0x00000000);
		// Bottom deep obsidian vignette for bold white PS5 hero title & pills
		dc.Draw()->RectVGradient(b.x, b.y + b.h * 0.34f, b.x2(), b.y2(), 0x18100804, 0xF0100804);
		// Left subtle shadow band
		dc.Draw()->RectVGradient(b.x, b.y, b.x + b.w * 0.56f, b.y2(), 0x44100804, 0xAA100804);
	}
	dc.Flush();
	dc.Begin();

	// 2. FLOATING PS5 TOP NAVIGATION BAR (Games | Library | Homebrew | Boost  ...  Icons + Status + Clock)
	static const char *tabLabels[4] = { "Games", "Library", "Homebrew", "Boost" };
	for (int i = 0; i < 4; ++i) {
		const bool active = (i == 0);
		const bool pressed = (pressedElement_ == 10 + i);
		const Bounds &r = topTabRects_[i];
		if (pressed) {
			dc.FillRoundRect(UI::Drawable(0x38FFFFFF), r, r.h * 0.5f);
		}
		uint32_t col = active ? 0xFFFFFFFF : 0x99DDE8F8;
		dc.DrawTextShadowRect(active ? dc.GetTheme().uiFontBig : dc.GetTheme().uiFont, tabLabels[i], r, col, ALIGN_CENTER);
		if (active) {
			// Crisp PlayStation 5 active underline glow
			Bounds ul = Bounds::FromCenterWH(r.centerX(), r.y2() - 2.0f, r.w * 0.52f, 3.0f);
			dc.FillRoundRect(UI::Drawable(0xFFFFFFFF), ul, 1.5f);
		}
	}

	// Top-Right floating PS5 circular icon buttons (Search, Load ISO, Settings, Profile Avatar)
	static const ImageID topIcons[4] = {
		ImageID("I_SEARCH"),
		ImageID("I_FOLDER_OPEN"),
		ImageID("I_GEAR"),
		ImageID("I_INFO"),
	};
	for (int i = 0; i < 4; ++i) {
		const Bounds &r = topIconRects_[i];
		const bool pressed = (pressedElement_ == 20 + i);
		dc.Flush();
		dc.BeginNoTex();
		if (i == 3) {
			// PlayStation 5 circular royal-blue Profile Avatar + live green online status dot!
			dc.Draw()->FillCircle(r.centerX(), r.centerY(), r.w * 0.48f, 20, pressed ? 0xFFFFFFFF : 0xFFCC6800);
			dc.Draw()->Circle(r.centerX(), r.centerY(), r.w * 0.48f, 1.6f, 20, 0.0f, 0xCCFFFFFF, 1.0f);
			dc.Draw()->FillCircle(r.x2() - 5.0f, r.y2() - 5.0f, 5.2f, 12, 0xFF55E838); // PS5 Online Green Dot!
		} else {
			dc.Draw()->FillCircle(r.centerX(), r.centerY(), r.w * 0.48f, 20, pressed ? 0xEEFFFFFF : 0x66140C08);
			dc.Draw()->Circle(r.centerX(), r.centerY(), r.w * 0.48f, 1.2f, 20, 0.0f, 0x38FFFFFF, 1.0f);
		}
		dc.Flush();
		dc.Begin();
		if (i == 3) {
			dc.DrawText(dc.GetTheme().uiFontSmall, "A", r.centerX(), r.centerY(), pressed ? 0xFF101828 : 0xFFFFFFFF, ALIGN_CENTER);
		} else {
			dc.Draw()->DrawImage(topIcons[i], r.centerX(), r.centerY(), 0.78f, pressed ? 0xFF101828 : 0xFFFFFFFF, ALIGN_CENTER);
		}
	}

	// Top-Right Live Clock + Battery + Gamepad Status (Landscape)
	if (!portrait) {
		std::string rightHud;
		std::string padName = X6881::GetConnectedGamepadName();
		if (!padName.empty()) {
			rightHud += "PAD  •  ";
		}
		if (System_GetPropertyBool(SYSPROP_CAN_READ_BATTERY_PERCENTAGE)) {
			int bat = System_GetPropertyInt(SYSPROP_BATTERY_PERCENTAGE);
			if (bat >= 0) rightHud += std::to_string(bat) + "%  •  ";
		}
		rightHud += PS5::GetFormattedClock();
		dc.DrawTextShadow(dc.GetTheme().uiFont, rightHud, b.x2() - padX, topTabRects_[0].centerY(), 0xF0FFFFFF, ALIGN_RIGHT | ALIGN_VCENTER);
	}

	// 3. PS5 UPPER-BAND HORIZONTAL GAME TILE CAROUSEL
	dc.PushScissor(Bounds(b.x, carouselBounds_.y - 10.0f, b.w, carouselBounds_.h + 24.0f));
	for (int i = 0; i < (int)tiles_.size(); ++i) {
		const Bounds &tr = tileRects_[i];
		if (tr.x2() < b.x - 40.0f || tr.x > b.x2() + 40.0f) continue;

		const auto &tile = tiles_[i];
		const float focusT = tile.animScale;
		const float rad = 14.0f + 4.0f * focusT;

		// Soft elevated PS5 tile shadow
		dc.DrawRectDropShadow(tr, 10.0f + 8.0f * focusT, 0.58f + 0.30f * focusT, 0x000000);

		if (tile.isLibraryTile) {
			// Sleek PS5 "Game Library" dark frosted glass tile!
			dc.FillRoundRect(UI::Drawable(colorAlpha(pal.glassFill, 0.88f)), tr, rad);
			dc.Draw()->DrawImage(ImageID("I_GRID"), tr.centerX(), tr.centerY() - 8.0f, 0.82f + 0.18f * focusT, 0xFFFFFFFF, ALIGN_CENTER);
			dc.DrawText(dc.GetTheme().uiFontTiny, "Library", tr.centerX(), tr.y2() - 14.0f, 0xE8FFFFFF, ALIGN_CENTER);
		} else {
			std::shared_ptr<GameInfo> gi = g_gameInfoCache->GetInfo(dc.GetDrawContext(), tile.path, GameInfoFlags::PARAM_SFO | GameInfoFlags::ICON);
			Draw::Texture *tex = (gi && gi->Ready(GameInfoFlags::ICON)) ? gi->icon.texture : nullptr;
			if (tex) {
				dc.FillRoundRect(UI::Drawable(0xFF140C08), tr, rad);
				dc.Flush();
				dc.GetDrawContext()->BindTexture(0, tex);
				dc.Draw()->DrawTexRect(tr.Inset(2.0f, 2.0f), 0.0f, 0.0f, 1.0f, 1.0f, whiteAlpha(0.84f + 0.16f * focusT));
				dc.Flush();
				dc.RebindTexture();
			} else {
				dc.FillRoundRect(UI::Drawable(colorAlpha(pal.glassFill, 0.90f)), tr, rad);
				std::string tname = gi ? gi->GetTitle() : tile.path.GetFilename();
				dc.DrawTextRect(dc.GetTheme().uiFontTiny, tname, tr.Inset(8.0f, 8.0f), 0xFFFFFFFF, ALIGN_CENTER | FLAG_WRAP_TEXT | FLAG_ELLIPSIZE_TEXT);
			}
			// Favorite pin indicator on top-right corner of tile
			if (tile.isFavorite) {
				Bounds starBadge(tr.x2() - 24.0f, tr.y + 6.0f, 18.0f, 18.0f);
				dc.FillRoundRect(UI::Drawable(0xCC120A05), starBadge, 9.0f);
				dc.DrawText(dc.GetTheme().uiFontTiny, "*", starBadge.centerX(), starBadge.centerY(), 0xFF68D0FF, ALIGN_CENTER);
			}
		}

		// Iconic PlayStation 5 crisp white double focus frame on selected tile!
		if (focusT > 0.05f) {
			PS5::DrawFocusGlowRing(dc, tr, rad, now, focusT);
		} else {
			dc.Draw()->DrawRoundRect(tr, rad, 0x2EFFFFFF, RoundRectStyle::OutlineThin, RoundCorners::All);
		}
	}
	dc.PopScissor();

	// 4. BOTTOM-LEFT PLAYSTATION 5 HERO GAME STAGE (Title + Badges + [Play Game] (•••) (★) [Boost])
	float reveal = PS5::EaseOutQuint(std::clamp((float)((now - heroRevealTime_) / 0.34), 0.0f, 1.0f));
	float slideUp = (1.0f - reveal) * 18.0f;

	const Path selPath = SelectedGamePath();
	const bool isLibSel = (selectedIndex_ >= 0 && selectedIndex_ < (int)tiles_.size() && tiles_[selectedIndex_].isLibraryTile);
	const bool hasAnyGames = (tiles_.size() > 1);

	if (!hasStorageAccess_) {
		float titleY = permBtnRect_.y - 94.0f + slideUp;
		dc.SetFontScale(1.38f, 1.38f);
		dc.DrawTextShadow(dc.GetTheme().uiFontBig, "Welcome to Asepsp", b.x + padX, titleY, whiteAlpha(reveal));
		dc.SetFontScale(1.0f, 1.0f);
		dc.DrawTextShadow(dc.GetTheme().uiFont, "Grant storage permission to display your PlayStation Portable library", b.x + padX, titleY + 46.0f, colorAlpha(0xFFE0D0C0, reveal));

		// Pure-white PS5 Primary Pill Button
		dc.FillRoundRect(UI::Drawable(pressedElement_ == 0 ? 0xFFD0D8E4 : 0xFFFFFFFF), permBtnRect_, permBtnRect_.h * 0.5f);
		dc.DrawText(dc.GetTheme().uiFont, "Grant Storage Permission", permBtnRect_.centerX(), permBtnRect_.centerY(), 0xFF140C08, ALIGN_CENTER);
	} else if (isLibSel || !hasAnyGames) {
		float titleY = playBtnRect_.y - 102.0f + slideUp;
		dc.DrawTextShadow(dc.GetTheme().uiFontSmall, "ASEPSP  •  PLAYSTATION 5 EDITION", b.x + padX, titleY - 26.0f, colorAlpha(pal.accent, reveal));
		dc.SetFontScale(1.42f, 1.42f);
		dc.DrawTextShadow(dc.GetTheme().uiFontBig, hasAnyGames ? "Game Library" : "Add Your PSP Games", b.x + padX, titleY, whiteAlpha(reveal));
		dc.SetFontScale(1.0f, 1.0f);
		dc.DrawTextShadow(dc.GetTheme().uiFontSmall,
			hasAnyGames ? "Browse folders, ISOs, homebrew, and pinned directories" : "Tap below to load an ISO/CSO/CHD or open your games folder",
			b.x + padX, titleY + 52.0f, colorAlpha(0xFFE0D6CC, reveal));

		// Pure-white PS5 Pill CTA
		dc.DrawRectDropShadow(playBtnRect_, 12.0f, 0.55f, 0x000000);
		dc.FillRoundRect(UI::Drawable(pressedElement_ == 0 ? 0xFFD0D8E4 : 0xFFFFFFFF), playBtnRect_, playBtnRect_.h * 0.5f);
		dc.DrawText(dc.GetTheme().uiFont, hasAnyGames ? "Open Library" : "Load Game ISO", playBtnRect_.centerX(), playBtnRect_.centerY(), 0xFF140C08, ALIGN_CENTER);
	} else {
		std::shared_ptr<GameInfo> gi = g_gameInfoCache->GetInfo(dc.GetDrawContext(), selPath, GameInfoFlags::PARAM_SFO);
		std::string title = gi ? ReplaceAll(gi->GetTitle(), "\n", " ") : selPath.GetFilename();
		if (title.empty()) title = selPath.GetFilename();
		std::string gameId = gi ? gi->id : "";

		// Platform + X6881 + FPS Unlock chips row above massive hero title
		float chipY = playBtnRect_.y - 118.0f + slideUp;
		float chipX = b.x + padX;
		auto drawChip = [&](const std::string &txt, uint32_t bg, uint32_t fg) {
			float cw = 0.0f, ch = 0.0f;
			dc.MeasureText(dc.GetTheme().uiFontTiny, 1.0f, 1.0f, txt, &cw, &ch, 0);
			Bounds cr(chipX, chipY, cw + 18.0f, 24.0f);
			dc.FillRoundRect(UI::Drawable(colorAlpha(bg, reveal)), cr, 12.0f);
			dc.Draw()->DrawRoundRect(cr, 12.0f, colorAlpha(0x40FFFFFF, reveal), RoundRectStyle::OutlineThin, RoundCorners::All);
			dc.DrawText(dc.GetTheme().uiFontTiny, txt, cr.centerX(), cr.centerY(), colorAlpha(fg, reveal), ALIGN_CENTER);
			chipX += cr.w + 8.0f;
		};
		drawChip("PSP", 0xEEFFFFFF, 0xFF100804);
		if (!gameId.empty()) drawChip(gameId, 0xAA26170E, 0xFFFFFFFF);
		if (g_Config.bX6881PerfFixes) drawChip("X6881 BOOST", 0xCC9A5200, 0xFFFFFFFF);
		if (g_Config.iUniversalFPSUnlock != (int)UniversalFPSUnlockMode::OFF) {
			drawChip(X6881::GetFPSUnlockShortName(g_Config.iUniversalFPSUnlock), 0xCC208040, 0xFFFFFFFF);
		}

		// MASSIVE crisp bold pure-white PlayStation 5 Hero Title
		dc.SetFontScale(portrait ? 1.24f : 1.48f, portrait ? 1.24f : 1.48f);
		Bounds heroTitleBounds(b.x + padX, chipY + 32.0f, b.w - padX * 2.0f, 56.0f);
		dc.DrawTextShadowRect(dc.GetTheme().uiFontBig, title, heroTitleBounds, whiteAlpha(reveal), ALIGN_LEFT | ALIGN_VCENTER | FLAG_ELLIPSIZE_TEXT);
		dc.SetFontScale(1.0f, 1.0f);

		// PRIMARY PURE-WHITE PLAYSTATION 5 "Play Game" CAPSULE PILL!
		Bounds playR = pressedElement_ == 0 ? playBtnRect_.Expand(-2.0f) : playBtnRect_;
		dc.DrawRectDropShadow(playR, 14.0f, 0.65f, 0x000000);
		dc.FillRoundRect(UI::Drawable(pressedElement_ == 0 ? 0xFFDCE4F0 : 0xFFFFFFFF), playR, playR.h * 0.5f);
		dc.Draw()->DrawImage(ImageID("I_PLAY"), playR.x + 34.0f, playR.centerY(), 0.78f, 0xFF100804, ALIGN_CENTER);
		dc.DrawText(dc.GetTheme().uiFont, "Play Game", playR.centerX() + 10.0f, playR.centerY(), 0xFF100804, ALIGN_CENTER);

		// CIRCULAR PS5 "•••" GAME OPTIONS BUTTON
		Bounds moreR = pressedElement_ == 1 ? moreBtnRect_.Expand(-2.0f) : moreBtnRect_;
		dc.Flush();
		dc.BeginNoTex();
		dc.Draw()->FillCircle(moreR.centerX(), moreR.centerY(), moreR.w * 0.5f, 24, pressedElement_ == 1 ? 0xEEFFFFFF : colorAlpha(pal.glassFill, 0.86f));
		dc.Draw()->Circle(moreR.centerX(), moreR.centerY(), moreR.w * 0.5f, 1.4f, 24, 0.0f, 0x48FFFFFF, 1.0f);
		dc.Flush();
		dc.Begin();
		dc.Draw()->DrawImage(ImageID("I_THREE_DOTS"), moreR.centerX(), moreR.centerY(), 0.85f, pressedElement_ == 1 ? 0xFF100804 : 0xFFFFFFFF, ALIGN_CENTER);

		// CIRCULAR PS5 "★" FAVORITE / PIN BUTTON
		const bool isFav = tiles_[selectedIndex_].isFavorite;
		Bounds favR = pressedElement_ == 2 ? favBtnRect_.Expand(-2.0f) : favBtnRect_;
		dc.Flush();
		dc.BeginNoTex();
		dc.Draw()->FillCircle(favR.centerX(), favR.centerY(), favR.w * 0.5f, 24,
			pressedElement_ == 2 ? 0xEEFFFFFF : (isFav ? colorAlpha(pal.accent, 0.86f) : colorAlpha(pal.glassFill, 0.86f)));
		dc.Draw()->Circle(favR.centerX(), favR.centerY(), favR.w * 0.5f, 1.4f, 24, 0.0f, 0x48FFFFFF, 1.0f);
		dc.Flush();
		dc.Begin();
		dc.DrawText(dc.GetTheme().uiFont, isFav ? "★" : "☆", favR.centerX(), favR.centerY(), pressedElement_ == 2 ? 0xFF100804 : 0xFFFFFFFF, ALIGN_CENTER);

		// FROSTED GLASS X6881 + FPS BOOST QUICK PILL
		if (boostPillRect_.x2() < b.x2() - padX) {
			Bounds bp = pressedElement_ == 3 ? boostPillRect_.Expand(-1.5f) : boostPillRect_;
			dc.FillRoundRect(UI::Drawable(colorAlpha(pal.glassFill, 0.82f)), bp, bp.h * 0.5f);
			dc.Draw()->DrawRoundRect(bp, bp.h * 0.5f, 0x3CFFFFFF, RoundRectStyle::OutlineThin, RoundCorners::All);
			std::string boostTxt = g_Config.bX6881PerfFixes ? "X6881 • FPS Hub" : "Performance Hub";
			dc.DrawText(dc.GetTheme().uiFontSmall, boostTxt, bp.centerX(), bp.centerY(), 0xFFFFFFFF, ALIGN_CENTER);
		}
	}

	// Bottom-right subtle PlayStation button legend (landscape)
	if (!portrait) {
		dc.DrawText(dc.GetTheme().uiFontTiny, "× Play   ○ Back   △ Options   L1/R1 Browse",
			b.x2() - padX, b.y2() - 22.0f, 0x88E0E8F8, ALIGN_RIGHT | ALIGN_VCENTER);
	}
}

bool PS5HomeView::Touch(const TouchInput &input) {
	if (input.flags & TouchInputFlags::DOWN) {
		pressedElement_ = -1;
		draggingCarousel_ = false;
		movedDuringDrag_ = false;
		dragStartX_ = input.x;
		lastTouchX_ = input.x;
		dragStartScroll_ = scrollX_;

		// Check Top Bar Tabs
		for (int i = 0; i < 4; ++i) {
			if (topTabRects_[i].Contains(input.x, input.y)) {
				pressedElement_ = 10 + i;
				return true;
			}
		}
		// Check Top-Right Icons
		for (int i = 0; i < 4; ++i) {
			if (topIconRects_[i].Contains(input.x, input.y)) {
				pressedElement_ = 20 + i;
				return true;
			}
		}
		// Check Carousel drag zone
		if (carouselBounds_.Contains(input.x, input.y)) {
			draggingCarousel_ = true;
			return true;
		}
		// Check Hero Action Buttons
		if (!hasStorageAccess_ && permBtnRect_.Contains(input.x, input.y)) {
			pressedElement_ = 0;
			return true;
		}
		if (playBtnRect_.Contains(input.x, input.y)) {
			pressedElement_ = 0;
			return true;
		}
		if (moreBtnRect_.Contains(input.x, input.y)) {
			pressedElement_ = 1;
			return true;
		}
		if (favBtnRect_.Contains(input.x, input.y)) {
			pressedElement_ = 2;
			return true;
		}
		if (boostPillRect_.Contains(input.x, input.y)) {
			pressedElement_ = 3;
			return true;
		}
	} else if (input.flags & TouchInputFlags::MOVE) {
		if (draggingCarousel_) {
			float dx = input.x - dragStartX_;
			if (fabsf(dx) > 10.0f) movedDuringDrag_ = true;
			scrollX_ = std::max(0.0f, dragStartScroll_ - dx);
			targetScrollX_ = scrollX_;
			lastTouchX_ = input.x;
			return true;
		}
	} else if (input.flags & TouchInputFlags::UP) {
		bool cancelled = (input.flags & TouchInputFlags::CANCEL) != 0;
		if (draggingCarousel_) {
			draggingCarousel_ = false;
			if (!cancelled && !movedDuringDrag_) {
				for (int i = 0; i < (int)tileRects_.size(); ++i) {
					if (tileRects_[i].Contains(input.x, input.y)) {
						if (i == selectedIndex_) {
							UI::PlayUISound(UI::UISound::CONFIRM);
							if (tiles_[i].isLibraryTile) {
								if (OnOpenLibrary) OnOpenLibrary();
							} else if (OnLaunchGame) {
								OnLaunchGame(tiles_[i].path);
							}
						} else {
							SetSelectedIndex(i, true);
						}
						return true;
					}
				}
			}
			return true;
		}

		int p = pressedElement_;
		pressedElement_ = -1;
		if (cancelled || p < 0) return false;

		if (p >= 10 && p < 14 && topTabRects_[p - 10].Contains(input.x, input.y)) {
			UI::PlayUISound(UI::UISound::SELECT);
			if (p == 11 && OnOpenLibrary) OnOpenLibrary();
			else if (p == 12 && OnOpenHomebrew) OnOpenHomebrew();
			else if (p == 13 && OnOpenBoost) OnOpenBoost();
			return true;
		}
		if (p >= 20 && p < 24 && topIconRects_[p - 20].Contains(input.x, input.y)) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			if (p == 20 && OnSearch) OnSearch();
			else if (p == 21 && OnLoadFile) OnLoadFile();
			else if (p == 22 && OnOpenSettings) OnOpenSettings();
			else if (p == 23 && OnOpenCredits) OnOpenCredits();
			return true;
		}
		if (p == 0) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			if (!hasStorageAccess_) {
				if (OnAllowStorage) OnAllowStorage();
			} else {
				Path sel = SelectedGamePath();
				if (sel.empty()) {
					if (tiles_.size() > 1) { if (OnOpenLibrary) OnOpenLibrary(); }
					else if (OnLoadFile) OnLoadFile();
				} else if (OnLaunchGame) {
					OnLaunchGame(sel);
				}
			}
			return true;
		}
		if (p == 1 && moreBtnRect_.Contains(input.x, input.y)) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			Path sel = SelectedGamePath();
			if (!sel.empty() && OnGameInfo) OnGameInfo(sel);
			return true;
		}
		if (p == 2 && favBtnRect_.Contains(input.x, input.y)) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			Path sel = SelectedGamePath();
			if (!sel.empty()) {
				X6881::ToggleFavoriteGame(sel.ToString());
				RefreshGames();
			}
			return true;
		}
		if (p == 3 && boostPillRect_.Contains(input.x, input.y)) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			if (OnOpenBoost) OnOpenBoost();
			return true;
		}
	}
	return false;
}

bool PS5HomeView::Key(const KeyInput &key) {
	if (!(key.flags & KeyInputFlags::DOWN)) return false;
	if (key.keyCode == NKCODE_DPAD_LEFT || key.keyCode == NKCODE_BUTTON_L1) {
		SetSelectedIndex(selectedIndex_ - 1, true);
		return true;
	}
	if (key.keyCode == NKCODE_DPAD_RIGHT || key.keyCode == NKCODE_BUTTON_R1) {
		SetSelectedIndex(selectedIndex_ + 1, true);
		return true;
	}
	if (UI::IsAcceptKey(key) || key.keyCode == NKCODE_BUTTON_A || key.keyCode == NKCODE_ENTER || key.keyCode == NKCODE_DPAD_CENTER) {
		UI::PlayUISound(UI::UISound::CONFIRM);
		if (!hasStorageAccess_) {
			if (OnAllowStorage) OnAllowStorage();
		} else if (selectedIndex_ >= 0 && selectedIndex_ < (int)tiles_.size()) {
			if (tiles_[selectedIndex_].isLibraryTile) {
				if (OnOpenLibrary) OnOpenLibrary();
			} else if (OnLaunchGame) {
				OnLaunchGame(tiles_[selectedIndex_].path);
			}
		}
		return true;
	}
	if (UI::IsInfoKey(key) || key.keyCode == NKCODE_BUTTON_Y) {
		Path sel = SelectedGamePath();
		if (!sel.empty() && OnGameInfo) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			OnGameInfo(sel);
			return true;
		}
	}
	if (key.keyCode == NKCODE_BUTTON_X) {
		if (OnOpenLibrary) {
			UI::PlayUISound(UI::UISound::SELECT);
			OnOpenLibrary();
			return true;
		}
	}
	if (key.keyCode == NKCODE_BUTTON_START || key.keyCode == NKCODE_MENU) {
		if (OnOpenSettings) {
			UI::PlayUISound(UI::UISound::CONFIRM);
			OnOpenSettings();
			return true;
		}
	}
	return false;
}

void PS5HomeView::Axis(const AxisInput &axis) {
	if (axis.axisId == JOYSTICK_AXIS_X || axis.axisId == JOYSTICK_AXIS_HAT_X) {
		double now = time_now_d();
		if (fabsf(axis.value) > 0.55f && (now - lastAxisNavTime_) > 0.22) {
			lastAxisNavTime_ = now;
			SetSelectedIndex(selectedIndex_ + (axis.value > 0 ? 1 : -1), true);
		}
	}
}
