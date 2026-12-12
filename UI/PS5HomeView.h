#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Common/File/Path.h"
#include "Common/UI/View.h"

class ScreenManager;

// 100% ground-up PlayStation 5 Home Dashboard view (zero PPSSPP legacy chrome!).
// Features: Floating PS5 Top Bar (Games | Library | Homebrew | Boost + Search/Load/Settings/Profile/Clock),
// Horizontal PS5 Game Tile Carousel with smooth spring scroll & white glowing focus ring,
// Full-bleed crossfading PIC1.PNG hero backdrop, and Bottom-Left PS5 Hero Stage ([Play Game] (•••) (★)).
class PS5HomeView : public UI::View {
public:
	PS5HomeView(ScreenManager *screenManager, UI::LayoutParams *layoutParams = nullptr);

	void RefreshGames();
	void SelectByPath(const Path &path);
	Path SelectedGamePath() const;

	bool CanBeFocused() const override { return true; }
	void Update() override;
	void Draw(UIContext &dc) override;
	bool Touch(const TouchInput &input) override;
	bool Key(const KeyInput &key) override;
	void Axis(const AxisInput &axis) override;
	void GetContentDimensions(const UIContext &dc, float &w, float &h) const override {
		w = 960.0f;
		h = 540.0f;
	}

	// Callbacks wired by MainScreen
	std::function<void(const Path &)> OnLaunchGame;
	std::function<void(const Path &)> OnGameInfo;
	std::function<void()> OnOpenLibrary;
	std::function<void()> OnOpenHomebrew;
	std::function<void()> OnOpenBoost;
	std::function<void()> OnOpenSettings;
	std::function<void()> OnOpenCredits;
	std::function<void()> OnLoadFile;
	std::function<void()> OnSearch;
	std::function<void()> OnAllowStorage;

private:
	struct TileEntry {
		Path path;
		bool isLibraryTile = false;
		bool isFavorite = false;
		float animScale = 0.0f;
	};

	struct BgLayer {
		Path path;
		double startTime = 0.0;
		double endTime = -1.0;
	};

	void SetSelectedIndex(int idx, bool playSound = true);
	void TriggerHeroChange();
	void ComputeLayout(const Bounds &b);

	ScreenManager *screenManager_ = nullptr;
	std::vector<TileEntry> tiles_;
	std::vector<BgLayer> bgLayers_;
	int selectedIndex_ = 0;

	// Smooth scroll & hero entrance animations
	float scrollX_ = 0.0f;
	float targetScrollX_ = 0.0f;
	double lastFrameTime_ = 0.0;
	double heroRevealTime_ = 0.0;
	double lastAxisNavTime_ = 0.0;

	// Touch drag & press states
	bool draggingCarousel_ = false;
	bool movedDuringDrag_ = false;
	float dragStartX_ = 0.0f;
	float dragStartScroll_ = 0.0f;
	float lastTouchX_ = 0.0f;
	int pressedElement_ = -1; // 0=Play, 1=More, 2=Fav, 3=Boost, 10..13=TopTabs, 20..23=TopIcons

	// Computed interactive hit rects (updated each Draw/ComputeLayout)
	Bounds topTabRects_[4];
	Bounds topIconRects_[4]; // 0=Search, 1=Load, 2=Settings, 3=Profile
	Bounds carouselBounds_;
	Bounds playBtnRect_;
	Bounds moreBtnRect_;
	Bounds favBtnRect_;
	Bounds boostPillRect_;
	Bounds permBtnRect_;
	std::vector<Bounds> tileRects_;

	bool hasStorageAccess_ = true;
};
