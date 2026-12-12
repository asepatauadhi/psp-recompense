#include "ppsspp_config.h"

#include <string>

#include "Common/Data/Text/I18n.h"
#include "Common/File/FileUtil.h"
#include "Common/System/Display.h"
#include "Common/System/OSD.h"
#include "Common/System/System.h"
#include "Common/UI/ScreenManager.h"
#include "Common/UI/View.h"
#include "Core/Config.h"
#include "Core/ConfigValues.h"
#include "Core/System.h"
#include "Core/X6881Optimizer.h"
#include "UI/GameSettingsScreen.h"
#include "UI/MiscScreens.h"
#include "UI/PS5Style.h"
#include "UI/SettingsPage.h"
#include "UI/Settings/MainSettingsPages.h"
#include "UI/TouchControlLayoutScreen.h"
#include "UI/TouchPresets.h"

void BuildRecompenseSettings(SettingsPage *page) {
	using namespace UI;
	SettingsPageHost *host = page->Host();

	// 1. INFINIX HOT 50 PRO (X6881) PERFORMANCE ENGINE
	page->Header(SettingText::Raw("Infinix Hot 50 Pro (X6881) Performance Engine"));
	page->Info(SettingText::Raw("Hardware Telemetry"), X6881::GetStatusSummary());
	page->Setting(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Optimizes MediaTek Helio G100 (2x Cortex-A76) & ARM Mali-G57 MC2 for maximum smoothness"))
		.OnChange([](UI::EventParams &) {
			if (g_Config.bX6881PerfFixes) {
				X6881::ApplyProfile((X6881PerfProfile)g_Config.iX6881PerfProfile, true);
			} else {
				X6881::ResetThreadAffinity();
				g_OSD.Show(OSDType::MESSAGE_INFO, "X6881 Performance Fixes Disabled", "", "I_GEAR_STAR", 2.0f, "x6881toggle");
			}
		});
	page->Setting(&g_Config.iX6881PerfProfile)
		.Enabled(&g_Config.bX6881PerfFixes)
		.OnChange([](UI::EventParams &) {
			X6881::ApplyProfile((X6881PerfProfile)g_Config.iX6881PerfProfile, true);
		});
	page->Setting(&g_Config.bX6881BigCorePinning)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Pins MIPS JIT thread to Cortex-A76 performance cores + 50us timer slack"));
	page->Setting(&g_Config.bX6881ADPFBoost)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Keeps Helio G100 clocks boosted via Android 14 ADPF during heavy frames"));
	page->Setting(&g_Config.bX6881SmartRefreshRate)
		.Enabled(&g_Config.bX6881PerfFixes)
		.Hint(SettingText::Raw("Runs PS5 menus at buttery 120Hz and locks gameplay to judder-free 60Hz cadence"));
	page->Setting(&g_Config.iSkipGPUReadbackMode)
		.Hint(SettingText::Raw("Skipping Mali-G57 TBDR readbacks yields +30-60% FPS in God of War, GTA & Tekken 6"));
	if (System_GetPropertyBool(SYSPROP_ENOUGH_RAM_FOR_FULL_ISO)) {
		page->Setting(&g_Config.bCacheFullIsoInRam)
			.EnabledFunc([] { return !PSP_IsInited(); })
			.Hint(SettingText::Raw("Uses 8GB RAM on X6881 to eliminate open-world storage streaming stutter"));
	}

	// 2. PLAYSTATION 5 UI & SMOOTH ANIMATIONS
	page->Header(SettingText::Raw("PlayStation 5 UI & Smooth Animations"));
	page->Setting(&g_Config.iPS5AccentTheme).OnChange([](UI::EventParams &) {
		PS5::SyncThemeFromConfig();
	});
	page->Setting(&g_Config.iPS5GameLaunchAnim)
		.Hint(SettingText::Raw("Plays the authentic full-screen PlayStation 5 game key-art reveal & chime on launch"));
	page->Setting(&g_Config.iPS5UISmoothness)
		.Hint(SettingText::Raw("Spring-physics focus rings, toggle switches, screen transitions & card hover zoom"));
	page->Setting(&g_Config.bPS5AmbientParticles);
	page->Setting(&g_Config.bPS5HomeGameBackdrop);
	page->Setting(&g_Config.bPS5GlassEffects);
	page->Setting(&g_Config.bPS5WelcomeChime);
	page->Setting(&g_Config.bPS5UIHaptics);

	// 3. QUALITY OF LIFE (QoL) SUITE
	page->Header(SettingText::Raw("Quality of Life & AMOLED Extras"));
	page->Setting(&g_Config.iPS5TelemetryHUD)
		.Hint(SettingText::Raw("Sleek PS5 translucent mini HUD showing live FPS, frame time, battery & temperature"));
	page->Setting(&g_Config.bAutoSaveOnExit)
		.Hint(SettingText::Raw("Automatically saves state to Slot 5 when exiting a game"));
	page->Setting(&g_Config.bQuickPauseOverlay)
		.Hint(SettingText::Raw("Adds PlayStation 5 Control Center quick toggles (Turbo, Quick Save/Load, Screenshot)"));
	page->Setting(&g_Config.bAmoledVividBoost)
		.Hint(SettingText::Raw("Enhances contrast & color vibrancy for Infinix Hot 50 Pro AMOLED display"))
		.OnChange([](UI::EventParams &) {
			X6881::ApplyAmoledVividBoost(g_Config.bAmoledVividBoost);
		});
	page->Choice(SettingText::Raw("Customize Touch Controls & Presets"), ImageID("I_CONTROLLER")).OpensScreen().OnClick([host](UI::EventParams &) {
		host->PageScreenManager()->push(new TouchControlLayoutScreen(host->PageGamePath()));
	});
	page->Choice(SettingText::Raw("Clear Shader & UI Cache"), ImageID("I_TRASHCAN")).OnClick([](UI::EventParams &) {
		Path cacheDir = GetSysDirectory(DIRECTORY_APP_CACHE);
		File::DeleteDirRecursively(cacheDir);
		File::CreateFullPath(cacheDir);
		g_OSD.Show(OSDType::MESSAGE_SUCCESS, "Cache Cleared", "Shaders will rebuild smoothly on next boot", "I_CHECKMARK", 2.5f, "clearcache");
	});
}

void BuildCreditsSettings(SettingsPage *page) {
	using namespace UI;
	SettingsPageHost *host = page->Host();

	page->Header(SettingText::Raw("PSP Recompense — PlayStation 5 Edition"));
	page->Info(SettingText::Raw("Edition"), "PSP Recompense v2.0 (PS5 + X6881)");
	page->Info(SettingText::Raw("Language"), "English Only (en_US)");

	page->Header(SettingText::Raw("Lead Creator & Mod Developer"));
	page->Info(SettingText::Raw("Adhi"), "Creator of PSP Recompense");
	page->Description(SettingText::Raw(
		"PlayStation 5 UI/UX complete rework, smooth spring animation engine, authentic PS5 game launch animation, "
		"Infinix Hot 50 Pro (X6881) Helio G100 + Mali-G57 MC2 performance fixes, custom DualSense/PSP button styles "
		"& layout presets, and Quality-of-Life enhancements."));

	page->Header(SettingText::Raw("Original PPSSPP Developers"));
	page->Info(SettingText::Raw("Henrik Rydgard (hrydgard)"), "Creator & Lead Developer of PPSSPP");
	page->Info(SettingText::Raw("PPSSPP Core Team"), "unknownbrackets & All Open-Source Contributors");
	page->Description(SettingText::Raw(
		"Built upon the extraordinary open-source PPSSPP v2.0 PSP emulator created by Henrik Rydgard and the "
		"worldwide PPSSPP developer community. Licensed under GPL v2.0+. Official website: https://www.ppsspp.org"));

	page->Header(SettingText::Raw("More"));
	page->Choice(SettingText::Raw("View Full Scrolling PPSSPP Credits"), ImageID("I_INFO")).OpensScreen().OnClick([host](UI::EventParams &) {
		host->PageScreenManager()->push(new CreditsScreen());
	});
	page->Choice(SettingText::Raw("Visit Official PPSSPP Website"), ImageID("I_LINK_OUT")).OnClick([](UI::EventParams &) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org");
	});
}
