#include "ppsspp_config.h"

#include <string>

#include "Common/Data/Text/I18n.h"
#include "Common/File/FileUtil.h"
#include "Common/System/Display.h"
#include "Common/System/NativeApp.h"
#include "Common/System/OSD.h"
#include "Common/System/System.h"
#include "Common/UI/Context.h"
#include "Common/UI/ScreenManager.h"
#include "Common/UI/View.h"
#include "Core/Config.h"
#include "Core/ConfigValues.h"
#include "Core/KeyMap.h"
#include "Core/System.h"
#include "Core/X6881Optimizer.h"
#include "UI/GameSettingsScreen.h"
#include "UI/MiscScreens.h"
#include "UI/PS5Style.h"
#include "UI/SettingsPage.h"
#include "UI/Settings/MainSettingsPages.h"
#include "UI/TouchControlLayoutScreen.h"
#include "UI/TouchPresets.h"

// TAB 1: Performance & FPS (Universal FPS Unlocker + Infinix Hot 50 Pro X6881 Boost Engine)
void BuildRecompenseSettings(SettingsPage *page) {
	using namespace UI;

	page->Header(SettingText::Raw("Hardware & Live Telemetry"));
	page->Info(SettingText::Raw("Device"), X6881::GetStatusSummary());
	std::string pad = X6881::GetConnectedGamepadName();
	page->Info(SettingText::Raw("Physical Gamepad"), pad.empty() ? "None Connected (Touch Mode)" : pad);

	page->Header(SettingText::Raw("Universal FPS Unlocker (All Games)"));
	page->Setting(&g_Config.iUniversalFPSUnlock)
		.Hint(SettingText::Raw("Unlocks 20/30 FPS VBlank caps across PSP games and boosts emulated CPU clock automatically"))
		.OnChange([](UI::EventParams &) {
			X6881::ApplyUniversalFPSUnlock((UniversalFPSUnlockMode)g_Config.iUniversalFPSUnlock, true);
		});
	page->Setting(&g_Config.iLockedCPUSpeed)
		.Hint(SettingText::Raw("Manual PSP CPU clock override (333-500 MHz recommended for unlocked 60 FPS)"));

	page->Header(SettingText::Raw("Infinix Hot 50 Pro (X6881) FPS Boost Engine"));
	page->Setting(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Optimizes Helio G100 (2x Cortex-A76) & ARM Mali-G57 MC2 Vulkan pipeline for maximum FPS"))
		.OnChange([](UI::EventParams &) {
			if (g_Config.bX6881PerfFixes) {
				X6881::ApplyProfile((X6881PerfProfile)g_Config.iX6881PerfProfile, true);
			} else {
				X6881::ResetThreadAffinity();
				g_OSD.Show(OSDType::MESSAGE_INFO, "X6881 Boost Disabled", "", "I_GEAR_STAR", 2.0f, "x6881toggle");
			}
		});
	page->Setting(&g_Config.iX6881PerfProfile)
		.Enabled(&g_Config.bX6881PerfFixes)
		.OnChange([](UI::EventParams &) {
			X6881::ApplyProfile((X6881PerfProfile)g_Config.iX6881PerfProfile, true);
		});
	page->Setting(&g_Config.bX6881BigCorePinning)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Pins MIPS JIT thread to Cortex-A76 performance cores with 50us timer slack"));
	page->Setting(&g_Config.bX6881ADPFBoost)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Keeps Helio G100 big cores boosted via Android 14 ADPF during heavy frames"));
	page->Setting(&g_Config.bX6881SmartRefreshRate)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Smooth 120Hz PS5 menus & locked 60Hz/120Hz cadence on AMOLED display"));
	page->Setting(&g_Config.iSkipGPUReadbackMode)
		.Hint(SettingText::Raw("Skipping Mali-G57 TBDR GPU readbacks yields +30-60% FPS in God of War, GTA & Tekken 6"));
	if (System_GetPropertyBool(SYSPROP_ENOUGH_RAM_FOR_FULL_ISO)) {
		page->Setting(&g_Config.bCacheFullIsoInRam)
			.EnabledFunc([] { return !PSP_IsInited(); })
			.Hint(SettingText::Raw("Caches entire PSP ISO in X6881 8GB RAM to eliminate streaming stutter"));
	}
	page->Setting(&g_Config.bAmoledVividBoost)
		.Hint(SettingText::Raw("Enhances contrast & color vibrancy for AMOLED screens"))
		.OnChange([](UI::EventParams &) {
			X6881::ApplyAmoledVividBoost(g_Config.bAmoledVividBoost);
		});
}

// TAB 3: PS5 Appearance (Clean, consolidated PlayStation 5 visual, animation & HUD controls)
void BuildPS5AppearanceSettings(SettingsPage *page) {
	using namespace UI;
	SettingsPageHost *host = page->Host();

	page->Header(SettingText::Raw("PlayStation 5 Theme & Backdrop"));
	page->Setting(&g_Config.iPS5AccentTheme).OnChange([](UI::EventParams &) {
		PS5::SyncThemeFromConfig();
	});
	page->Setting(&g_Config.bPS5HomeGameBackdrop)
		.Hint(SettingText::Raw("Displays full-bleed dynamic game artwork behind the PS5 Home carousel"));
	page->Setting(&g_Config.bPS5AmbientParticles);
	page->Setting(&g_Config.bPS5GlassEffects);
	page->Setting(&g_Config.iBackgroundAnimation);

	page->Header(SettingText::Raw("Animations & Feedback"));
	page->Setting(&g_Config.iPS5GameLaunchAnim)
		.Hint(SettingText::Raw("Full-screen PlayStation 5 key-art reveal & chime when launching games"));
	page->Setting(&g_Config.bPS5ColdBootSplash);
	page->Setting(&g_Config.iPS5UISmoothness);
	page->Setting(&g_Config.bPS5WelcomeChime);
	page->Setting(&g_Config.bPS5UIHaptics);

	page->Header(SettingText::Raw("HUD & Screen Scale"));
	page->Setting(&g_Config.iPS5TelemetryHUD)
		.Hint(SettingText::Raw("Sleek PS5 translucent pill showing FPS, frame time, battery & device temp"));
	page->Setting(&g_Config.iUIScaleFactor).OnChange([host](UI::EventParams &) {
		const float dpiMul = UIScaleFactorToMultiplier(g_Config.iUIScaleFactor);
		g_display.Recalculate(-1, -1, -1, -1, dpiMul);
		host->PageScreenManager()->getUIContext()->InvalidateAtlas();
		NativeResized();
	});
	page->Setting(&g_Config.iNotificationPos);
}

// TAB 6: System & Tools (Tidy unified hub linking QoL, PSP System, General, Networking & Tools)
void BuildAsepspSystemSettings(SettingsPage *page, SystemPageState *state) {
	using namespace UI;

	page->Header(SettingText::Raw("Asepsp Quality of Life"));
	page->Setting(&g_Config.bAutoSaveOnExit)
		.Hint(SettingText::Raw("Automatically saves progress to Slot 5 whenever you exit a game"));
	page->Setting(&g_Config.bQuickPauseOverlay)
		.Hint(SettingText::Raw("Shows PlayStation 5 Control Center quick toggles in the Pause menu"));
	page->Choice(SettingText::Raw("Clear Shader & UI Cache"), ImageID("I_TRASHCAN")).OnClick([](UI::EventParams &) {
		Path cacheDir = GetSysDirectory(DIRECTORY_APP_CACHE);
		File::DeleteDirRecursively(cacheDir);
		File::CreateFullPath(cacheDir);
		g_OSD.Show(OSDType::MESSAGE_SUCCESS, "Cache Cleared", "Shaders will rebuild cleanly on next launch", "I_CHECKMARK", 2.5f, "clearcache");
	});

	page->Header(SettingText::Raw("Core Emulator & Advanced Submenus"));
	page->Link(SettingText::Raw("PSP System, Cheats, Save States & Storage"), I18NCat::SYSTEM, [state](SettingsPage *sub) {
		BuildSystemSettings(sub, state);
	}).Image(ImageID("I_PSP"));
	page->Link(SettingText::Raw("Screen Rotation, Immersive Mode & General"), I18NCat::SYSTEM, [state](SettingsPage *sub) {
		BuildGeneralSettings(sub, state);
	}).Image(ImageID("I_SLIDERS"));
	page->Link(SettingText::Raw("Networking & Multiplayer (Adhoc / Infra)"), I18NCat::NETWORKING, &BuildNetworkingSettings)
		.Image(ImageID("I_WIFI"));
	page->Link(SettingText::Raw("Developer Tools & Savedata Manager"), I18NCat::MAINSETTINGS, &BuildToolsSettings)
		.Image(ImageID("I_TOOLS"));
}

// TAB 7: About & Credits (Prominent credits to Adhi & Original PPSSPP Developers)
void BuildCreditsSettings(SettingsPage *page) {
	using namespace UI;
	SettingsPageHost *host = page->Host();

	page->Header(SettingText::Raw("Asepsp — PlayStation 5 Edition"));
	page->Info(SettingText::Raw("App Name"), "Asepsp (PS5 UI + X6881 + FPS Unlocker)");
	page->Info(SettingText::Raw("Base Core"), "PPSSPP v2.0 ARM64 (English Only)");

	page->Header(SettingText::Raw("Lead Creator & Mod Developer"));
	page->Info(SettingText::Raw("Adhi"), "Creator & Lead Developer of Asepsp");
	page->Description(SettingText::Raw(
		"Ground-up PlayStation 5 Home, Control Center & Settings rework, smooth spring animation engine, "
		"authentic PS5 game launch splash, Universal 60/120 FPS Unlocker, Infinix Hot 50 Pro (X6881) "
		"Helio G100 + Mali-G57 MC2 performance boost engine, Android gamepad detection fix, and "
		"6 procedurally designed custom touch button styles with layout presets."));

	page->Header(SettingText::Raw("Original PPSSPP Developers"));
	page->Info(SettingText::Raw("Henrik Rydgard (hrydgard)"), "Creator & Lead Developer of PPSSPP");
	page->Info(SettingText::Raw("PPSSPP Core Team"), "unknownbrackets & Worldwide Open-Source Contributors");
	page->Description(SettingText::Raw(
		"Powered by the open-source PPSSPP v2.0 PSP emulator core by Henrik Rydgard and the PPSSPP team. "
		"Licensed under GPL v2.0+. Official site: https://www.ppsspp.org"));

	page->Header(SettingText::Raw("Links"));
	page->Choice(SettingText::Raw("View Full Scrolling PPSSPP Credits"), ImageID("I_INFO")).OpensScreen().OnClick([host](UI::EventParams &) {
		host->PageScreenManager()->push(new CreditsScreen());
	});
	page->Choice(SettingText::Raw("Visit Official PPSSPP Website"), ImageID("I_LINK_OUT")).OnClick([](UI::EventParams &) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org");
	});
}
