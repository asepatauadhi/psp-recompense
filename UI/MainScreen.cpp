// Copyright (c) 2013- PPSSPP Project.

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 2.0 or later versions.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License 2.0 for more details.

// A copy of the GPL 2.0 should have been included with the program.
// If not, see http://www.gnu.org/licenses/

// Official git repository and contact information can be found at
// https://github.com/hrydgard/ppsspp and http://www.ppsspp.org/.

#include <algorithm>
#include <cmath>
#include <sstream>

#include "ppsspp_config.h"

#include "Common/CPUDetect.h"
#include "Common/System/System.h"
#include "Common/UI/Root.h"
#include "Common/UI/Context.h"
#include "Common/UI/View.h"
#include "Common/UI/ViewGroup.h"

#include "Common/UI/ScreenManager.h"
#include "Common/File/FileUtil.h"
#include "Common/StringUtils.h"
#include "Core/System.h"
#include "Core/Util/RecentFiles.h"
#include "Core/ELF/ParamSFO.h"
#include "Core/Util/GameManager.h"

#include "UI/BackgroundAudio.h"
#include "UI/EmuScreen.h"
#include "UI/MainScreen.h"
#include "UI/GamePacker.h"
#include "UI/GameScreen.h"
#include "UI/GameInfoCache.h"
#include "Common/System/OSD.h"
#include "UI/GameSettingsScreen.h"
#include "UI/IAPScreen.h"
#include "UI/RemoteISOScreen.h"
#include "UI/DisplayLayoutScreen.h"
#include "UI/SavedataScreen.h"
#include "UI/InstallUpdateScreen.h"
#include "UI/InstallZipScreen.h"
#include "UI/InstallPkgScreen.h"
#include "UI/Background.h"
#include "UI/GameBrowser.h"
#include "UI/PS5Style.h"
#include "UI/PS5HomeView.h"
#include "Core/X6881Optimizer.h"
#include "Core/Config.h"
#include "Core/Loaders.h"
#include "Common/Data/Text/I18n.h"
#include "Core/Util/DarwinFileSystemServices.h" // For the browser

#include "Core/HLE/sceUmd.h"
#include "Core/Util/PSARUnpack.h"

bool MainScreen::showHomebrewTab = false;

#ifdef DARWIN_CLOUD_DOWNLOADS
// A file LaunchFile() is waiting for iCloud to download. MainScreen::update() launches it when it's done.
static Path g_cloudLaunchPath;
#endif

void DropCloudLaunch() {
#ifdef DARWIN_CLOUD_DOWNLOADS
	g_cloudLaunchPath.clear();
#endif
}

static void LaunchInEmuScreen(ScreenManager *screenManager, Screen *currentScreen, EmuScreen *emuScreen) {
	if (currentScreen) {
		screenManager->cancelScreensAbove(currentScreen);
	}
	screenManager->switchScreen(emuScreen);
}

static void LaunchFile(ScreenManager *screenManager, Screen *currentScreen, const Path &path) {
	if (GamePacker::IsPacking(path)) {
		// Can't play it while it's read (and maybe replaced), so show its progress instead.
		screenManager->push(new GameScreen(path, false));
		return;
	}

#ifdef DARWIN_CLOUD_DOWNLOADS
	{
		// Reading it below would block until it's downloaded.
		std::string error;
		switch (DarwinStartCloudDownload(path, &error)) {
		case CloudFileState::Downloading:
			g_cloudLaunchPath = path;
			return;
		case CloudFileState::Busy:
			g_OSD.Show(OSDType::MESSAGE_WARNING, error);
			return;
		default:
			DropCloudLaunch();
			break;
		}
	}
#endif

	std::string extension = path.GetFileExtension();
	if (extension == ".zip" || extension == ".7z") {
		// If is a zip file, we have a screen for that.
		screenManager->push(new InstallZipScreen(path));
	} else if (extension == ".pkg") {
		// A game update package - not something to boot, something to install.
		screenManager->push(new InstallPkgScreen(path));
	} else {
		// Check if we already know that this game isn't playable.
		// If coming from the main screen, the info will already be computed here since the icon is displayed etc.
		// Otherwise (launching from a file association, a shortcut, drag-and-drop...) we have to block until
		// it's available - we can't decide what to do below without it. HIGH, so we don't wait behind
		// whatever else is queued, like a search's loads for every game in a big list.
		// Only the file type at first: just a few of the cases below need the PARAM.SFO, and reading
		// it out of a disc image costs more disk access.
		std::shared_ptr<GameInfo> info = g_gameInfoCache->GetInfo(nullptr, path, GameInfoFlags::FILE_TYPE, nullptr, GameInfoFlags::EMPTY, TaskPriority::HIGH);
		info->WaitUntilReady(GameInfoFlags::FILE_TYPE);
		const auto waitForParamSFO = [&]() {
			g_gameInfoCache->GetInfo(nullptr, path, GameInfoFlags::PARAM_SFO, nullptr, GameInfoFlags::EMPTY, TaskPriority::HIGH);
			info->WaitUntilReady(GameInfoFlags::PARAM_SFO);
		};

		switch (info->fileType) {
		case IdentifiedFileType::PSP_UMD_VIDEO_ISO:
		{
			// The XMB plays it, if there's one to boot. Otherwise we show info about it.
			const Path vshPath = GetUmdVideoVSHPath();
			if (vshPath.empty()) {
				screenManager->push(new GameScreen(path, false));
			} else {
				LaunchInEmuScreen(screenManager, currentScreen, new EmuScreen(vshPath, path, true));
			}
			return;
		}
		case IdentifiedFileType::PSP_ISO:
		{
			// A disc with both a game and video on it. The XMB would start the game by itself, so for
			// the video, it comes up without auto-start and the disc waits in the Video column.
			const Path vshPath = GetUmdVideoVSHPath();
			if (vshPath.empty()) {
				break;
			}
			std::unique_ptr<FileLoader> fileLoader(ConstructFileLoader(path));
			if (!fileLoader || !(DetectUmdDiscType(fileLoader.get()) & PSP_UMD_TYPE_VIDEO)) {
				break;
			}
			if (!UmdHasBootableGame(fileLoader.get())) {
				// The game is only a placeholder, so there's just the video.
				LaunchInEmuScreen(screenManager, currentScreen, new EmuScreen(vshPath, path, false));
				return;
			}
			auto ga = GetI18NCategory(I18NCat::GAME);
			const std::vector<std::string> choices = { std::string(ga->T("Play game")), std::string(ga->T("Watch video")) };
			UI::ListPopupScreen *popup = new UI::ListPopupScreen(ga->T("This disc has both a game and video"), choices, -1, [=](int choice) {
				if (choice == 0) {
					LaunchInEmuScreen(screenManager, currentScreen, new EmuScreen(path));
				} else if (choice == 1) {
					LaunchInEmuScreen(screenManager, currentScreen, new EmuScreen(vshPath, path, false));
				}
			});
			popup->SetChoiceIcons({ { 0, ImageID("I_PLAY") }, { 1, ImageID("I_UMD_VIDEO_ISO") } });
			screenManager->push(popup);
			return;
		}
		case IdentifiedFileType::PSP_SAVEDATA_DIRECTORY:
		{
			// Show the savedata popup, why not?
			waitForParamSFO();
			std::string title = SanitizeString(info->GetTitle(), StringRestriction::NoLineBreaksOrSpecials, 0, 200);
			screenManager->push(new SavedataPopupScreen(Path(), path, true, title));
			return;
		}
		case IdentifiedFileType::PSP_PBP:
		case IdentifiedFileType::PSP_PBP_DIRECTORY:
		{
			// A firmware updater can't be run (CPU_Init refuses it), only installed.
			waitForParamSFO();
			if (info->id == "MSTKUPDATE") {
				std::string title = info->GetTitle();  // includes the version.
				// The unpacker wants the PBP itself, not the folder it happens to sit in.
				const Path pbpPath = info->fileType == IdentifiedFileType::PSP_PBP ? path : path / "EBOOT.PBP";
				screenManager->push(new InstallUpdateScreen(pbpPath, title));
				return;
			}
			break;
		}
		default:
			break;
		}
		// Otherwise let the EmuScreen take care of it, including error handling.
		LaunchInEmuScreen(screenManager, currentScreen, new EmuScreen(path));
	}
}

static bool IsTempPath(const Path &str) {
	std::string item = str.ToString();

#ifdef _WIN32
	// Normalize slashes.
	item = ReplaceAll(item, "/", "\\");
#endif

	std::vector<std::string> tempPaths = System_GetPropertyStringVec(SYSPROP_TEMP_DIRS);
	for (auto temp : tempPaths) {
#ifdef _WIN32
		temp = ReplaceAll(temp, "/", "\\");
		if (!temp.empty() && temp[temp.size() - 1] != '\\')
			temp += "\\";
#else
		if (!temp.empty() && temp[temp.size() - 1] != '/')
			temp += "/";
#endif
		if (startsWith(item, temp))
			return true;
	}

	return false;
}

// Leaving a game creates a new MainScreen, which should come back on the tab the game was
// launched from. The default tab setting is only for the first one after startup.
static int g_lastMainScreenTab = -1;
// Tab indices shift when the Recent tab isn't shown, so the saved tab only applies if this matches.
static bool g_lastMainScreenHadRecent = false;

MainScreen::MainScreen() {
	g_BackgroundAudio.SetGame(Path());
	packGeneration_ = GamePacker::Generation();
}

MainScreen::~MainScreen() {
	// RemoteISOBrowseScreen derives from us, but with tabs of its own.
	if (tabHolder_ && createdMainTabs_) {
		g_lastMainScreenTab = tabHolder_->GetCurrentTab();
		g_lastMainScreenHadRecent = recentTabShown_;
	}
	g_BackgroundAudio.SetGame(Path());
}

bool MainScreen::WantsTextInput() const {
	// We don't want to pop a software keyboard on the main screen, just for type-to-search.
	return !System_GetPropertyBool(SYSPROP_KEYBOARD_IS_SOFT);
}


#if PPSSPP_PLATFORM(IOS)
constexpr std::string_view getGamesUri = "https://www.ppsspp.org/getgames_ios/";
constexpr std::string_view getHomebrewUri = "https://www.ppsspp.org/gethomebrew_ios/";
#else
constexpr std::string_view getGamesUri = "https://www.ppsspp.org/getgames/";
constexpr std::string_view getHomebrewUri = "https://www.ppsspp.org/gethomebrew/";
#endif
constexpr std::string_view remoteGamesUri = "https://www.ppsspp.org/docs/reference/disc-streaming/";

void MainScreen::CreateRecentTab() {
	using namespace UI;
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	LinearLayout *tabContainer = new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
	tabContainer->SetSpacing(0.0f);
	SearchBar *search = tabContainer->Add(new SearchBar(new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, Margins(8, 8, 8, 0))));

	ScrollView *scrollView = tabContainer->Add(new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, 1.0f)));
	scrollView->SetTag("MainScreenRecentGames");

	bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;

	GameBrowser *tabRecentGames = new GameBrowser(GetRequesterToken(),
		Path("!RECENT"), BrowseFlags::NONE, portrait, &g_Config.iGameBrowserView1, screenManager(), "", "",
		new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
	tabRecentGames->SetSearchBar(search);

	scrollView->Add(tabRecentGames);
	gameBrowsers_.push_back(tabRecentGames);

	tabHolder_->AddTab(mm->T("Recent"), ImageID::invalid(), tabContainer);
	tabRecentGames->OnChoice.Handle(this, &MainScreen::OnGameSelectedInstant);
	tabRecentGames->OnHoldChoice.Handle(this, &MainScreen::OnGameSelected);
	tabRecentGames->OnHighlight.Handle(this, &MainScreen::OnGameHighlight);
}

GameBrowser *MainScreen::CreateBrowserTab(const Path &path, std::string_view title, std::string_view howToTitle, std::string_view howToUri, BrowseFlags browseFlags, int *viewMode, float *scrollPos, I18NCat titleCat) {
	using namespace UI;
	auto mm = GetI18NCategory(titleCat);

	const bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;

	LinearLayout *tabContainer = new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
	tabContainer->SetSpacing(0.0f);
	SearchBar *search = tabContainer->Add(new SearchBar(new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT)));

	ScrollView *scrollView = tabContainer->Add(new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, 1.0f)));
	scrollView->SetTag(title);  // Re-use title as tag, should be fine.

	GameBrowser *gameBrowser = new GameBrowser(GetRequesterToken(), path, browseFlags, portrait, viewMode, screenManager(),
		mm->T(howToTitle), howToUri,
		new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));

	gameBrowser->SetSearchBar(search);

	scrollView->Add(gameBrowser);
	gameBrowsers_.push_back(gameBrowser);

	tabHolder_->AddTab(mm->T(title), ImageID::invalid(), tabContainer);
	if (scrollPos) {
		scrollView->RememberPosition(scrollPos);
	}

	gameBrowser->OnChoice.Handle(this, &MainScreen::OnGameSelectedInstant);
	gameBrowser->OnHoldChoice.Handle(this, &MainScreen::OnGameSelected);
	gameBrowser->OnHighlight.Handle(this, &MainScreen::OnGameHighlight);

	return gameBrowser;
}

class LogoView : public UI::AnchorLayout {
public:
	LogoView(bool portrait, UI::LayoutParams *layoutParams) : UI::AnchorLayout(layoutParams), portrait_(portrait) {}
	void Draw(UIContext &dc) override {
		using namespace UI;
		UI::AnchorLayout::Draw(dc);

		const AtlasImage *iconImg = dc.Draw()->GetAtlas()->getImage(GetIconID());
		if (!iconImg) {
			return;
		}

		const PS5::Palette &pal = PS5::GetPalette();
		dc.Draw()->DrawImage(GetIconID(), bounds_.x, bounds_.y + 2, 0.92f);

		if (bounds_.w < iconImg->w + 110) {
			return;
		}

		dc.Flush();
		const float textX = bounds_.x + iconImg->w + 8.0f;
		dc.DrawTextShadow(dc.GetTheme().uiFontBig, "PSP Recompense", textX, bounds_.y + 6.0f, 0xFFFFFFFF);
		std::string subStr = g_Config.bX6881PerfFixes ? "PS5 EDITION  •  X6881" : "PLAYSTATION 5 EDITION";
		dc.DrawText(dc.GetTheme().uiFontTiny, subStr, textX, bounds_.y + 42.0f, pal.accent);
	}

	void GetContentDimensions(const UIContext &dc, float &w, float &h) const override {
		const AtlasImage *iconImg = dc.Draw()->GetAtlas()->getImage(GetIconID());
		w = iconImg->w;
		h = iconImg->h;
	}

	bool Touch(const TouchInput &touch) override {
		bool retval = UI::AnchorLayout::Touch(touch);
		if (!portrait_ && (touch.flags & TouchInputFlags::DOWN) && bounds_.Contains(touch.x, touch.y) && touch.y >= bounds_.y2() - 20) {
			auto di = GetI18NCategory(I18NCat::DIALOG);
			System_CopyStringToClipboard(PPSSPP_GIT_VERSION);
			g_OSD.Show(OSDType::MESSAGE_INFO, ApplySafeSubstitutions(di->T("Copied to clipboard: %1"), PPSSPP_GIT_VERSION), 0.0f, "copyToClip");
			return true;
		}
		return retval;
	}

private:
	ImageID GetIconID() const {
		return System_GetPropertyBool(SYSPROP_APP_GOLD) ? ImageID("I_ICON_GOLD") : ImageID("I_ICON");
	}

	const bool portrait_;
};

void MainScreen::CreateMainButtons(UI::LinearLayout *parent, bool portrait) {
	using namespace UI;
	auto mm = GetI18NCategory(I18NCat::MAINMENU);
	auto di = GetI18NCategory(I18NCat::DIALOG);
	const bool showGold = System_GetPropertyInt(SYSPROP_DEVICE_TYPE) != DEVICE_TYPE_VR;
	// Previously we hid the gold button when you already had gold, by setting showGold to this:
	// !System_GetPropertyBool(SYSPROP_APP_GOLD) && (System_GetPropertyInt(SYSPROP_DEVICE_TYPE) != DEVICE_TYPE_VR);

	if (portrait) {
		parent->Add(new Spacer(1.0f, new LinearLayoutParams(1.0f)));
		if (System_GetPropertyBool(SYSPROP_HAS_FILE_BROWSER)) {
			parent->Add(new Choice(ImageID("I_FOLDER_OPEN"), new LinearLayoutParams()))->OnClick.Handle(this, &MainScreen::OnLoadFile);
		}
		parent->Add(new Choice(ImageID("I_GEAR_STAR"), new LinearLayoutParams()))->OnClick.Add([this](UI::EventParams &) {
			auto *settings = new GameSettingsScreen(Path());
			settings->OpenTab("GameSettingsRecompense");
			this->screenManager()->push(settings);
		});
		parent->Add(new Choice(ImageID("I_GEAR"), new LinearLayoutParams()))->OnClick.Handle(this, &MainScreen::OnGameSettings);
		parent->Add(new Choice(ImageID("I_INFO"), new LinearLayoutParams()))->OnClick.Handle(this, &MainScreen::OnCredits);
		parent->SetRoundCorners();
		return;
	} else {
		ChoiceGroupList *buttons = parent->Add(new ChoiceGroupList());
		buttons->SetPadding(Margins(0));
		buttons->SetSpacing(12.0f);

		ChoiceGroup *ps5Hub = buttons->Add(new ChoiceGroup());
		Choice *hubBtn = ps5Hub->Add(new Choice(g_Config.bX6881PerfFixes ? "PS5 & X6881 Turbo" : "PS5 & X6881 Hub", ImageID("I_GEAR_STAR")));
		hubBtn->SetHighlighted(true);
		hubBtn->OnClick.Add([this](UI::EventParams &) {
			auto *settings = new GameSettingsScreen(Path());
			settings->OpenTab("GameSettingsRecompense");
			this->screenManager()->push(settings);
		});

		ChoiceGroup *mainButtons = buttons->Add(new ChoiceGroup());

		if (System_GetPropertyBool(SYSPROP_HAS_FILE_BROWSER)) {
			mainButtons->Add(new Choice(mm->T("Load", "Load Game..."), ImageID("I_FOLDER_OPEN")))->OnClick.Handle(this, &MainScreen::OnLoadFile);
		}
		mainButtons->Add(new Choice(mm->T("Game Settings", "Settings"), ImageID("I_GEAR")))->OnClick.Handle(this, &MainScreen::OnGameSettings);
		mainButtons->Add(new Choice("Credits (Adhi & PPSSPP)", ImageID("I_INFO")))->OnClick.Add([this](UI::EventParams &) {
			auto *settings = new GameSettingsScreen(Path());
			settings->OpenTab("GameSettingsCredits");
			this->screenManager()->push(settings);
		});

		// Exit button.

		// Officially, iOS apps should not have exit buttons. Remove it to maximize app store review chances.
		// (The exit button previously created problems on Android, but now we allow it in landscape mode.)
#if !PPSSPP_PLATFORM(IOS_APP_STORE)
		Choice *exitButton = buttons->Add(new Choice(di->T("Exit")));
		exitButton->OnClick.Add([](UI::EventParams &e) {
			// Let's make sure the config was saved, since it may not have been.
			if (!g_Config.Save("MainScreen::OnExit")) {
				System_Toast("Failed to save settings!\nCheck permissions, or try to restart the device.");
			}
			UpdateUIState(UISTATE_EXIT);
			// Request the framework to exit cleanly.
			System_ExitApp();
		});
		exitButton->SetRoundCorners(RoundCorners::All);
		if (g_Config.bHideExitButton) {
			exitButton->SetVisibility(V_GONE);
		}
#endif
	}
}

void MainScreen::CreateViews() {
	using namespace UI;

	const bool vertical = GetDeviceOrientation() == DeviceOrientation::Portrait;
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	if (backFromStore_ || showHomebrewTab) {
		ps5Mode_ = 2;
		backFromStore_ = false;
		showHomebrewTab = false;
	}

	root_ = new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, FILL_PARENT));
	((LinearLayout *)root_)->SetSpacing(0.0f);
	gameBrowsers_.clear();
	tabHolder_ = nullptr;
	ps5HomeView_ = nullptr;

	// MODE 0 (DEFAULT): 100% AUTHENTIC PLAYSTATION 5 HOME DASHBOARD (ZERO PPSSPP OLD CHROME!)
	if (ps5Mode_ == 0) {
		ps5HomeView_ = new PS5HomeView(screenManager(), new LinearLayoutParams(FILL_PARENT, FILL_PARENT, 1.0f));
		ps5HomeView_->OnLaunchGame = [this](const Path &p) {
			LaunchFile(screenManager(), nullptr, p);
		};
		ps5HomeView_->OnGameInfo = [this](const Path &p) {
			restoreFocusGamePath_ = p;
			g_BackgroundAudio.SetGame(p);
			lockBackgroundAudio_ = true;
			screenManager()->push(new GameScreen(p, false));
		};
		ps5HomeView_->OnOpenLibrary = [this]() {
			ps5Mode_ = 1;
			RecreateViews();
		};
		ps5HomeView_->OnOpenHomebrew = [this]() {
			ps5Mode_ = 2;
			RecreateViews();
		};
		ps5HomeView_->OnOpenBoost = [this]() {
			auto *s = new GameSettingsScreen(Path());
			s->OpenTab("GameSettingsPerformance");
			screenManager()->push(s);
		};
		ps5HomeView_->OnOpenSettings = [this]() {
			screenManager()->push(new GameSettingsScreen(Path()));
		};
		ps5HomeView_->OnOpenCredits = [this]() {
			auto *s = new GameSettingsScreen(Path());
			s->OpenTab("GameSettingsCredits");
			screenManager()->push(s);
		};
		ps5HomeView_->OnLoadFile = [this]() {
			UI::EventParams dummy{};
			OnLoadFile(dummy);
		};
		ps5HomeView_->OnSearch = [this]() {
			ps5Mode_ = 1;
			RecreateViews();
			if (System_GetPropertyBool(SYSPROP_HAS_TEXT_INPUT_DIALOG)) {
				auto se = GetI18NCategory(I18NCat::SEARCH);
				System_InputBoxGetString(GetRequesterToken(), se->T("Search term"), searchFilter_, false, [this](std::string_view value, int) {
					searchFilter_ = StripSpaces(value);
					searchChanged_ = true;
				});
			}
		};
		ps5HomeView_->OnAllowStorage = [this]() {
			System_AskForPermission(SYSTEM_PERMISSION_STORAGE);
		};
		if (!restoreFocusGamePath_.empty()) {
			ps5HomeView_->SelectByPath(restoreFocusGamePath_);
		}
		root_->Add(ps5HomeView_);
		root_->SetDefaultFocusView(ps5HomeView_);
		root_->SetTag("mainroot");
		return;
	}

	// MODE 1 (Library) & MODE 2 (Homebrew): Sleek PS5 Floating Top Nav Bar + Full PS5 GameBrowser!
	LinearLayout *topNav = new LinearLayout(ORIENT_HORIZONTAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, Margins(16, 12, 16, 6)));
	topNav->SetSpacing(10.0f);

	Choice *backHome = topNav->Add(new Choice("PS5 Home", ImageID("I_CHEVRON_LEFT"), new LinearLayoutParams(WRAP_CONTENT, 48.0f)));
	backHome->SetRoundCorners(RoundCorners::All);
	backHome->OnClick.Add([this](UI::EventParams &) {
		ps5Mode_ = 0;
		RecreateViews();
	});

	Choice *libBtn = topNav->Add(new Choice("Library", new LinearLayoutParams(WRAP_CONTENT, 48.0f)));
	libBtn->SetRoundCorners(RoundCorners::All);
	if (ps5Mode_ == 1) libBtn->SetHighlighted(true);
	libBtn->OnClick.Add([this](UI::EventParams &) {
		ps5Mode_ = 1;
		RecreateViews();
	});

	Choice *hbBtn = topNav->Add(new Choice("Homebrew", new LinearLayoutParams(WRAP_CONTENT, 48.0f)));
	hbBtn->SetRoundCorners(RoundCorners::All);
	if (ps5Mode_ == 2) hbBtn->SetHighlighted(true);
	hbBtn->OnClick.Add([this](UI::EventParams &) {
		ps5Mode_ = 2;
		RecreateViews();
	});

	topNav->Add(new Spacer(new LinearLayoutParams(1.0f)));

	if (System_GetPropertyBool(SYSPROP_HAS_FILE_BROWSER)) {
		Choice *loadBtn = topNav->Add(new Choice(ImageID("I_FOLDER_OPEN"), new LinearLayoutParams(48.0f, 48.0f)));
		loadBtn->SetRoundCorners(RoundCorners::All);
		loadBtn->OnClick.Handle(this, &MainScreen::OnLoadFile);
	}
	Choice *setBtn = topNav->Add(new Choice(ImageID("I_GEAR"), new LinearLayoutParams(48.0f, 48.0f)));
	setBtn->SetRoundCorners(RoundCorners::All);
	setBtn->OnClick.Handle(this, &MainScreen::OnGameSettings);

	root_->Add(topNav);

	bool hasStorageAccess = !System_GetPropertyBool(SYSPROP_SUPPORTS_PERMISSIONS) ||
		System_GetPermissionStatus(SYSTEM_PERMISSION_STORAGE) == PERMISSION_STATUS_GRANTED;

	if (hasStorageAccess) {
		SearchBar *search = root_->Add(new SearchBar(new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, Margins(16, 4, 16, 4))));
		ScrollView *scrollView = root_->Add(new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, 1.0f, Margins(12, 0, 12, 0))));
		scrollView->SetTag(ps5Mode_ == 1 ? "PS5LibraryBrowser" : "PS5HomebrewBrowser");

		const bool isLib = (ps5Mode_ == 1);
		GameBrowser *browser = new GameBrowser(GetRequesterToken(),
			isLib ? Path(g_Config.currentDirectory) : GetSysDirectory(DIRECTORY_GAME),
			isLib ? BrowseFlags::STANDARD : BrowseFlags::HOMEBREW_STORE,
			vertical,
			isLib ? &g_Config.iGameBrowserView2 : &g_Config.iGameBrowserView3,
			screenManager(),
			isLib ? mm->T("How to get games") : mm->T("How to get homebrew & demos"),
			isLib ? getGamesUri : getHomebrewUri,
			new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
		browser->SetSearchBar(search);
		browser->OnChoice.Handle(this, &MainScreen::OnGameSelectedInstant);
		browser->OnHoldChoice.Handle(this, &MainScreen::OnGameSelected);
		browser->OnHighlight.Handle(this, &MainScreen::OnGameHighlight);
		scrollView->Add(browser);
		gameBrowsers_.push_back(browser);
		root_->SetDefaultFocusView(browser);
	} else {
		LinearLayout *holder = new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, 1.0f, Margins(24, 40)));
		Button *allowBtn = holder->Add(new Button("Grant Storage Permission", new LinearLayoutParams(WRAP_CONTENT, 54.0f, 0.0f, Gravity::G_HCENTER)));
		allowBtn->SetPadding(32, 14);
		allowBtn->OnClick.Handle(this, &MainScreen::OnAllowStorage);
		root_->Add(holder);
		root_->SetDefaultFocusView(allowBtn);
	}

	root_->SetTag("mainroot");
}

bool MainScreen::key(const KeyInput &key) {
	if (key.flags & KeyInputFlags::DOWN) {
		if (UI::IsEscapeKey(key) && ps5Mode_ != 0) {
			ps5Mode_ = 0;
			UI::PlayUISound(UI::UISound::BACK);
			RecreateViews();
			return true;
		}
		if (key.keyCode == NKCODE_F && (key.flags & KEY_MOD_SHORTCUT) && System_GetPropertyBool(SYSPROP_HAS_TEXT_INPUT_DIALOG)) {
			auto se = GetI18NCategory(I18NCat::SEARCH);
			System_InputBoxGetString(GetRequesterToken(), se->T("Search term"), searchFilter_, false, [this](std::string_view value, int) {
				searchFilter_ = StripSpaces(value);
				searchChanged_ = true;
			});
		}
	}

	bool retval = UIBaseScreen::key(key);
	if (retval) {
		return true;
	}

	// This is not a DialogScreen so we have to implement behavior here too.
	// However we add a small safety hatch by checking for gamepad, and for now we only allow this behavior
	// on Android. Might reconsider for other platforms.
	#if PPSSPP_PLATFORM(ANDROID)
	if (key.flags & KeyInputFlags::DOWN) {
		if ((key.deviceId == DEVICE_ID_PAD_0 || key.deviceId == DEVICE_ID_XINPUT_0) && UI::IsEscapeKey(key)) {
			System_ExitApp();
		}
	}
	#endif
	return true;
}

void MainScreen::RefreshGamesTab() {
	// Games comes after Recent, when that's shown.
	const size_t gamesTab = recentTabShown_ ? 1 : 0;
	if (gamesTab < gameBrowsers_.size()) {
		gameBrowsers_[gamesTab]->RequestRefresh();
	}
}

void MainScreen::OnAllowStorage(UI::EventParams &e) {
	System_AskForPermission(SYSTEM_PERMISSION_STORAGE);
}

// See Config::SupportsUpgradeCheck() if you add more platforms.
void MainScreen::OnDownloadUpgrade(UI::EventParams &e) {
#if PPSSPP_PLATFORM(ANDROID)
	// Go to app store
	if (System_GetPropertyBool(SYSPROP_APP_GOLD)) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "market://details?id=org.ppsspp.ppssppgold");
	} else {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "market://details?id=org.ppsspp.ppsspp");
	}
#elif PPSSPP_PLATFORM(WINDOWS)
	System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org/download");
#elif PPSSPP_PLATFORM(IOS_APP_STORE)
	System_LaunchUrl(LaunchUrlType::BROWSER_URL, "itms-apps://itunes.apple.com/app/id6496972903");
#else
	// Go directly to ppsspp.org and let the user sort it out
	// (for details and in case downloads doesn't have their platform.)
	System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org/");
#endif
}

void MainScreen::sendMessage(UIMessage message, const char *value) {
	// Always call the base class method first to handle the most common messages.
	UIBaseScreen::sendMessage(message, value);

	if (message == UIMessage::REQUEST_GAME_BOOT) {
		LaunchFile(screenManager(), this, Path(value));
	} else if (message == UIMessage::PERMISSION_GRANTED && !strcmp(value, "storage")) {
		RecreateViews();
	} else if (message == UIMessage::RECENT_FILES_CHANGED) {
		RecreateViews();
	}
}

void MainScreen::update() {
	UIScreen::update();
	UpdateUIState(UISTATE_MENU);

#ifdef DARWIN_CLOUD_DOWNLOADS
	if (!g_cloudLaunchPath.empty()) {
		std::string error;
		switch (DarwinCloudDownloadState(g_cloudLaunchPath, &error)) {
		case CloudFileState::Downloading:
		case CloudFileState::Busy:
			break;
		case CloudFileState::Local:
		{
			const Path path = g_cloudLaunchPath;
			g_cloudLaunchPath.clear();
			g_gameInfoCache->Forget(path);
			LaunchFile(screenManager(), this, path);
			break;
		}
		case CloudFileState::Failed:
			g_OSD.Show(OSDType::MESSAGE_ERROR, g_cloudLaunchPath.GetFilename(), error);
			g_cloudLaunchPath.clear();
			break;
		case CloudFileState::Cancelled:
			g_cloudLaunchPath.clear();
			break;
		}
	}
#endif

	if (packGeneration_ != GamePacker::Generation()) {
		// A pack finished: a new file, and maybe the original gone.
		packGeneration_ = GamePacker::Generation();
		const GamePacker::Result result = GamePacker::LastResult();
		if (restoreFocusGamePath_ == result.oldPath) {
			restoreFocusGamePath_ = result.newPath;
		}
		for (auto browser : gameBrowsers_) {
			browser->RequestRefresh();
		}
	}

	if (searchChanged_) {
		for (auto browser : gameBrowsers_) {
			if (browser->GetVisibility() == UI::V_VISIBLE) {
				browser->SetSearchFilter(searchFilter_, false);
			}
		}
		searchChanged_ = false;
	}
}

void MainScreen::OnLoadFile(UI::EventParams &e) {
	if (System_GetPropertyBool(SYSPROP_HAS_FILE_BROWSER)) {
		auto mm = GetI18NCategory(I18NCat::MAINMENU);
		System_BrowseForFile(GetRequesterToken(), mm->T("Load"), BrowseFileType::BOOTABLE, [](std::string_view value, int) {
			System_PostUIMessage(UIMessage::REQUEST_GAME_BOOT, value);
		});
	}
}

void MainScreen::DrawBackground(UIContext &dc) {
	if (ps5Mode_ == 0) {
		// PS5HomeView renders its own full-bleed crossfading PIC1.PNG hero art directly.
		return;
	}
	if (!g_Config.bPS5HomeGameBackdrop) {
		return;
	}
	// On PS5 Home, automatically showcase the most recent game's full-bleed hero artwork when nothing is focused!
	if (highlightedBackgrounds_.empty() && g_recentFiles.HasAny()) {
		const auto recents = g_recentFiles.GetRecentFiles();
		if (!recents.empty()) {
			highlightedBackgrounds_.push_back({ Path(recents[0]), time_now_d(), -1.0 });
		}
	}
	if (highlightedBackgrounds_.empty()) {
		return;
	}

	constexpr float fadeTime = 0.35f;
	double now = time_now_d();
	bool drewAny = false;

	for (auto iter = highlightedBackgrounds_.begin(); iter != highlightedBackgrounds_.end(); ) {
		std::shared_ptr<GameInfo> ginfo = g_gameInfoCache->GetInfo(dc.GetDrawContext(), iter->gamePath, GameInfoFlags::PIC1);
		float timeSinceStart = float(now - std::max(iter->startTime, ginfo->pic1.timeLoaded));
		float alpha = PS5::EaseOutQuint(std::clamp(timeSinceStart / fadeTime, 0.0f, 1.0f));
		if (iter->endTime > 0.0) {
			float fadeOutAlpha = std::max(0.0f, float(now - iter->endTime) / fadeTime);
			if (fadeOutAlpha > 1.0f) {
				iter = highlightedBackgrounds_.erase(iter);
				continue;
			}
			alpha *= 1.0f - fadeOutAlpha;
		}
		iter++;

		if (!ginfo->pic1.texture) {
			continue;
		}

		DrawBackgroundTexture(dc, ginfo->pic1.texture, Lin::Vec3(0.0f, 0.0f, 0.0f), alpha * 0.62f);
		drewAny = true;
	}

	if (drewAny) {
		// PS5 cinematic readability gradient scrim over full-bleed game key art
		const Bounds sb = dc.GetBounds();
		dc.Flush();
		dc.BeginNoTex();
		dc.Draw()->RectVGradient(sb.x, sb.y, sb.x2(), sb.y2(), 0x88140A05, 0xCC120804);
		dc.Flush();
		dc.Begin();
	}
}

void MainScreen::DrawForeground(UIContext &dc) {
	// Sleek PlayStation 5 Cold-Start Welcome Fade (runs once on app startup!)
	static double g_coldStartAnim = -1.0;
	if (g_Config.bPS5ColdBootSplash) {
		const double now = time_now_d();
		if (g_coldStartAnim < 0.0) {
			g_coldStartAnim = now;
		}
		const double elapsed = now - g_coldStartAnim;
		if (elapsed < 1.15) {
			float fade = 1.0f - PS5::EaseInOutCubic(std::clamp((float)((elapsed - 0.55) / 0.60), 0.0f, 1.0f));
			if (fade > 0.005f) {
				const Bounds sb = dc.GetBounds();
				dc.Flush();
				dc.BeginNoTex();
				dc.Draw()->RectVGradient(sb.x, sb.y, sb.x2(), sb.y2(),
					colorAlpha(0xFF180B04, fade), colorAlpha(0xFF0E0602, fade));
				dc.Flush();
				dc.Begin();
				float sc = 0.94f + 0.06f * PS5::EaseOutQuint(std::clamp((float)(elapsed / 0.45), 0.0f, 1.0f));
				dc.Draw()->DrawImage(ImageID("I_ICON"), sb.centerX(), sb.centerY() - 32.0f, 1.35f * sc, whiteAlpha(fade), ALIGN_CENTER);
				dc.SetFontScale(1.35f, 1.35f);
				dc.DrawTextShadow(dc.GetTheme().uiFontBig, "Asepsp", sb.centerX(), sb.centerY() + 44.0f, whiteAlpha(fade), ALIGN_CENTER);
				dc.SetFontScale(1.0f, 1.0f);
				dc.DrawText(dc.GetTheme().uiFontTiny, "PLAYSTATION 5 EDITION  •  BY ADHI", sb.centerX(), sb.centerY() + 80.0f, colorAlpha(0xFFFFC888, fade * 0.9f), ALIGN_CENTER);
				dc.Flush();
			}
		}
	}
	if (ps5Mode_ != 0 && GetDeviceOrientation() == DeviceOrientation::Landscape) {
		PS5::DrawTopStatusPill(dc, dc.GetLayoutBounds(LayoutMode(), UseImmersiveMode(), ReserveHiddenNavBar()));
	}
}

void MainScreen::DrawBackgroundFor(UIContext &dc, const Path &gamePath, float alpha) {
	::DrawGameBackground(dc, gamePath, Lin::Vec3(0.f, 0.f, 0.f), alpha);
}

void MainScreen::OnGameSelected(UI::EventParams &e) {
	Path path(e.s);
	std::shared_ptr<GameInfo> ginfo = g_gameInfoCache->GetInfo(nullptr, path, GameInfoFlags::FILE_TYPE);
	if (ginfo->fileType == IdentifiedFileType::PSP_SAVEDATA_DIRECTORY) {
		return;
	}
	if (g_GameManager.GetState() == GameManagerState::INSTALLING)
		return;

	// Restore focus if it was highlighted (e.g. by gamepad.)
	restoreFocusGamePath_ = highlightedGamePath_;
	g_BackgroundAudio.SetGame(path);
	lockBackgroundAudio_ = true;
	screenManager()->push(new GameScreen(path, false));
}

void MainScreen::InstantHighlight(const Path &path) {
	// Clear the previous highlight immediately, so we don't have multiple at once.
	highlightedBackgrounds_.clear();
	highlightedBackgrounds_.push_back({path, 0.0f, -1.0});
}

void MainScreen::OnGameHighlight(UI::EventParams &e) {
	using namespace UI;

	Path path(e.s);

	const FocusFlags focusFlags = (FocusFlags)e.a;

	if (path == highlightedGamePath_ && (focusFlags & FocusFlags::GOT_FOCUS)) {
		// Already highlighted, nothing to do.
		return;
	}

	if (focusFlags & FocusFlags::LOST_FOCUS) {
		// Lost focus, so we want to fade out the background.

		// Trigger fadeouts on any active highlights.
		for (auto &iter : highlightedBackgrounds_) {
			if (iter.endTime < 0.0) {
				iter.endTime = time_now_d();
			}
		}
		highlightedGamePath_.clear();
		// Focus moved to another game or view, or the mouse or a touch took it (which focuses what was
		// clicked before it turns keyboard focus off, so that's CAUSE_OTHER): fade the music out with
		// the background. Not on a screen change, so it keeps playing on the game's details screen.
		if (focusFlags & (FocusFlags::CAUSE_FOCUS_MOVE | FocusFlags::CAUSE_KB_FOCUS_DISABLED | FocusFlags::CAUSE_OTHER)) {
			g_BackgroundAudio.SetGame(Path());
		}
		return;
	}

	highlightedGamePath_ = path;

	_dbg_assert_(!path.empty());

	if (path.empty()) {
		// Nothing highlighed? Exit.
		return;
	}

	// Add a new entry to the highlight list.
	highlightedBackgrounds_.push_back({path, time_now_d(), -1.0});
	if ((!highlightedGamePath_.empty() || (focusFlags & FocusFlags::LOST_FOCUS)) && !lockBackgroundAudio_) {
		g_BackgroundAudio.SetGame(highlightedGamePath_);
	}

	lockBackgroundAudio_ = false;
}

void MainScreen::OnGameSelectedInstant(UI::EventParams &e) {
	ScreenManager *screen = screenManager();
	LaunchFile(screen, nullptr, Path(e.s));
}

void MainScreen::OnGameSettings(UI::EventParams &e) {
	// Not passing a game ID, changing the global settings.
	screenManager()->push(new GameSettingsScreen(Path()));
}

void MainScreen::OnCredits(UI::EventParams &e) {
	screenManager()->push(new CreditsScreen());
}

void LaunchBuyGold(ScreenManager *screenManager) {
	screenManager->push(new IAPScreen(System_GetPropertyBool(SYSPROP_USE_IAP)));
}

void MainScreen::OnPPSSPPOrg(UI::EventParams &e) {
	System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org");
}

void MainScreen::OnForums(UI::EventParams &e) {
	System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://forums.ppsspp.org");
}

void MainScreen::dialogFinished(const Screen *dialog, DialogResult result) {
	std::string tag = dialog->tag();
	if (tag == "Store") {
		backFromStore_ = true;
		RecreateViews();
	} else if (tag == "Game") {
		if (static_cast<const GameScreen *>(dialog)->GameRemoved()) {
			restoreFocusGamePath_.clear();
			g_BackgroundAudio.SetGame(Path());
			for (auto browser : gameBrowsers_) {
				browser->RequestRefresh();
			}
			if (ps5HomeView_) {
				ps5HomeView_->RefreshGames();
			}
		} else if (!restoreFocusGamePath_.empty()) {
			if (ps5HomeView_) {
				ps5HomeView_->RefreshGames();
				ps5HomeView_->SelectByPath(restoreFocusGamePath_);
			} else if (UI::IsFocusMovementEnabled()) {
				InstantHighlight(restoreFocusGamePath_);
				if (tabHolder_) {
					int tab = tabHolder_->GetCurrentTab();
					if (tab >= 0 && tab < (int)gameBrowsers_.size()) {
						gameBrowsers_[tab]->FocusGame(restoreFocusGamePath_);
					}
				}
			}
			restoreFocusGamePath_.clear();
		} else {
			g_BackgroundAudio.SetGame(Path());
		}
	} else if (tag == "GameSettings") {
		if (ps5HomeView_) {
			ps5HomeView_->RefreshGames();
		}
	} else if (tag == "InstallZip") {
		INFO_LOG(Log::System, "InstallZip finished, refreshing");
		RefreshGamesTab();
		if (ps5HomeView_) {
			ps5HomeView_->RefreshGames();
		}
	} else if (tag == "IAP") {
		// Gold status may have changed.
		RecreateViews();
	} else if (tag == "Upload") {
		// Files may have been uploaded.
		RecreateViews();
	} else if (tag == "SavedataPopup") {
		// We must have come from the file browser tab.
		RefreshGamesTab();
	}
}

std::string_view UmdReplaceScreen::GetTitle() const {
	auto pa = GetI18NCategory(I18NCat::PAUSE);
	return insert_ ? pa->T("Insert UMD") : pa->T("Switch UMD");
}

void UmdReplaceScreen::CreateContentViews(UI::ViewGroup *parent) {
	using namespace UI;
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	const bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;

	TabHolder *tabs = new TabHolder(ORIENT_HORIZONTAL, 64, TabHolderFlags::Default, nullptr, nullptr, new LinearLayoutParams(FILL_PARENT, FILL_PARENT, 1.0f));
	tabs->SetTag("UmdReplace");
	tabs->SetClip(true);
	parent->Add(tabs);

	if (g_Config.iMaxRecent > 0) {
		ScrollView *scrollRecentGames = new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
		scrollRecentGames->SetTag("UmdReplaceRecentGames");
		GameBrowser *tabRecentGames = new GameBrowser(GetRequesterToken(),
			Path("!RECENT"), BrowseFlags::UMDS_ONLY, portrait, &g_Config.iGameBrowserView1, screenManager(), "", "",
			new LinearLayoutParams(FILL_PARENT, FILL_PARENT));
		scrollRecentGames->Add(tabRecentGames);
		tabs->AddTab(mm->T("Recent"), ImageID::invalid(), scrollRecentGames);
		tabRecentGames->OnChoice.Handle(this, &UmdReplaceScreen::OnGameSelected);
		tabRecentGames->OnHoldChoice.Handle(this, &UmdReplaceScreen::OnGameSelected);
	}
	ScrollView *scrollAllGames = new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT));
	scrollAllGames->SetTag("UmdReplaceAllGames");

	GameBrowser *tabAllGames = new GameBrowser(GetRequesterToken(), Path(g_Config.currentDirectory), BrowseFlags::STANDARD | BrowseFlags::UMDS_ONLY, portrait, &g_Config.iGameBrowserView2, screenManager(),
		"", "", new LinearLayoutParams(FILL_PARENT, FILL_PARENT));

	scrollAllGames->Add(tabAllGames);

	tabs->AddTab(mm->T("Games"), ImageID::invalid(), scrollAllGames);

	tabAllGames->OnChoice.Handle(this, &UmdReplaceScreen::OnGameSelected);

	tabAllGames->OnHoldChoice.Handle(this, &UmdReplaceScreen::OnGameSelected);

	if (g_recentFiles.HasAny()) {
		tabs->SetCurrentTab(0, true);
	} else if (g_Config.iMaxRecent > 0) {
		tabs->SetCurrentTab(1, true);
	}
}

void UmdReplaceScreen::CreateSettingsViews(UI::ViewGroup *parent, bool inPopup) {
	using namespace UI;
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	if (System_GetPropertyBool(SYSPROP_HAS_FILE_BROWSER)) {
		ChoiceGroupList *settings = parent->Add(new ChoiceGroupList());
		ChoiceGroup *choices = settings->Add(new ChoiceGroup());
		choices->Add(new Choice(mm->T("Load", "Load..."), ImageID("I_FOLDER_OPEN")))->OnClick.Add([this](UI::EventParams &e) {
			auto mm = GetI18NCategory(I18NCat::MAINMENU);
			System_BrowseForFile(GetRequesterToken(), mm->T("Load"), BrowseFileType::BOOTABLE, [this](std::string_view value, int) {
				UseDisc(Path(value));
				TriggerFinish(DR_OK);
			});
		});
	}
}

void UmdReplaceScreen::update() {
	UIBaseDialogScreen::update();
	UpdateUIState(UISTATE_PAUSEMENU);
}

void UmdReplaceScreen::OnGameSelected(UI::EventParams &e) {
	UseDisc(Path(e.s));
	TriggerFinish(DR_OK);
}

void UmdReplaceScreen::UseDisc(const Path &path) {
	if (!insert_) {
		__UmdReplace(path);
		return;
	}
	std::string error;
	if (!__UmdInsert(path, &error)) {
		g_OSD.Show(OSDType::MESSAGE_ERROR, error);
	}
}

void GridSettingsPopupScreen::CreatePopupContents(UI::ViewGroup *parent) {
	using namespace UI;

	auto di = GetI18NCategory(I18NCat::DIALOG);
	auto sy = GetI18NCategory(I18NCat::SYSTEM);
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	ScrollView *scroll = parent->Add(new ScrollView(ORIENT_VERTICAL, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, 1.0f)));

	PopupChoiceGroupList *groupList = scroll->Add(new PopupChoiceGroupList());

	ChoiceGroup *group = groupList->Add(new ChoiceGroup());

	// Same order as GameBrowserViewMode.
	static const char *defaultTabs[] = { "Recent", "Games", "Homebrew & Demos" };
	group->Add(new PopupMultiChoice(&g_Config.iDefaultTab, sy->T("Default tab"), defaultTabs, 0, ARRAY_SIZE(defaultTabs), I18NCat::MAINMENU, screenManager()));

	ChoiceGroup *iconSizeGroup = groupList->Add(new ChoiceGroup(sy->T("Icon size")));
	iconSizeGroup->Add(new Choice(sy->T("Increase size")))->OnClick.Add([this](UI::EventParams &e) {
		StepGameBrowserIconScale(viewMode_, true);
		screenManager()->RecreateAllViews();
	});
	iconSizeGroup->Add(new Choice(sy->T("Decrease size")))->OnClick.Add([this](UI::EventParams &e) {
		StepGameBrowserIconScale(viewMode_, false);
		screenManager()->RecreateAllViews();
	});

	ChoiceGroup *extraInfoGroup = groupList->Add(new ChoiceGroup(sy->T("Display Extra Info")));
	extraInfoGroup->Add(new CheckBox(&g_Config.bShowIDOnGameIcon, sy->T("Show ID")));
	extraInfoGroup->Add(new CheckBox(&g_Config.bShowRegionOnGameIcon, sy->T("Show region flag")));

	if (g_Config.iMaxRecent > 0) {
		ChoiceGroup *recentGroup = groupList->Add(new ChoiceGroup(sy->T("Clear Recent")));
		recentGroup->Add(new Choice(sy->T("Clear Recent Games List")))->OnClick.Add([this](UI::EventParams &e) {
			auto di = GetI18NCategory(I18NCat::DIALOG);
			auto sy = GetI18NCategory(I18NCat::SYSTEM);
			// dialogFinished closes this popup once the prompt is gone.
			screenManager()->push(new MessagePopupScreen(sy->T("Clear Recent"), sy->T("ClearRecentConfirm", "Clear the \"Recent\" list? Your games won't be deleted."), di->T("Clear"), di->T("Cancel"), [this](bool yes) {
				if (yes) {
					g_recentFiles.Clear();
					recentCleared_ = true;
				}
			}));
		});
	}
}

void GridSettingsPopupScreen::dialogFinished(const Screen *dialog, DialogResult result) {
	if (!recentCleared_) {
		return;
	}
	recentCleared_ = false;
	UI::EventParams e{};
	OnRecentChanged.Trigger(e);
	TriggerFinish(DR_OK);
}
