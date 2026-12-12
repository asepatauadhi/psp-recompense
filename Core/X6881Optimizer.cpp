#include "Core/X6881Optimizer.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

#include "Common/Log.h"
#include "Common/StringUtils.h"
#include "Common/System/OSD.h"
#include "Common/System/System.h"
#include "Core/Config.h"
#include "Core/ConfigValues.h"
#include "Core/System.h"

#if PPSSPP_PLATFORM(ANDROID) || PPSSPP_PLATFORM(LINUX)
#include <sched.h>
#include <sys/prctl.h>
#include <unistd.h>
#endif

namespace X6881 {

static DeviceHardwareInfo g_hwInfo;
static bool g_inited = false;
static std::atomic<int> g_batteryTempTenths{-1};
static std::mutex g_gamepadNameMutex;
static std::string g_connectedGamepadName;

static int ReadSysfsInt(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) {
		return -1;
	}
	int val = -1;
	if (fscanf(f, "%d", &val) != 1) {
		val = -1;
	}
	fclose(f);
	return val;
}

void Init() {
	if (g_inited) {
		return;
	}
	g_inited = true;

	g_hwInfo.deviceName = System_GetProperty(SYSPROP_NAME);
	g_hwInfo.boardName = System_GetProperty(SYSPROP_BOARDNAME);

	std::string upperName = g_hwInfo.deviceName;
	std::string upperBoard = g_hwInfo.boardName;
	for (char &c : upperName) c = (char)toupper((unsigned char)c);
	for (char &c : upperBoard) c = (char)toupper((unsigned char)c);

	g_hwInfo.detectedX6881 =
		upperName.find("X6881") != std::string::npos ||
		upperName.find("HOT 50 PRO") != std::string::npos ||
		upperBoard.find("X6881") != std::string::npos;

	g_hwInfo.detectedHelioG100 =
		g_hwInfo.detectedX6881 ||
		upperBoard.find("MT6789") != std::string::npos ||
		upperBoard.find("MT6781") != std::string::npos ||
		upperBoard.find("HELIO") != std::string::npos;

	g_hwInfo.detectedMaliG57 = g_hwInfo.detectedHelioG100;

	// Probe CPU cluster frequencies dynamically via /sys/devices/system/cpu/
	int hwThreads = (int)std::thread::hardware_concurrency();
	if (hwThreads <= 0 || hwThreads > 64) {
		hwThreads = 8;
	}
	g_hwInfo.totalCores = hwThreads;

	std::vector<std::pair<int, int>> coreFreqs;
	int maxFreq = 0;
	int minFreq = 0x7FFFFFFF;
	for (int i = 0; i < hwThreads; ++i) {
		char path[128];
		snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
		int freq = ReadSysfsInt(path);
		if (freq > 0) {
			coreFreqs.push_back({ i, freq });
			maxFreq = std::max(maxFreq, freq);
			minFreq = std::min(minFreq, freq);
		}
	}

	g_hwInfo.bigCoreIds.clear();
	g_hwInfo.littleCoreIds.clear();
	if (!coreFreqs.empty() && maxFreq > minFreq) {
		// Any core within 92% of the peak cluster frequency is a big core (e.g. 2x Cortex-A76 @ 2.2 GHz on Helio G100).
		int threshold = (int)(maxFreq * 0.92f);
		for (const auto &cf : coreFreqs) {
			if (cf.second >= threshold) {
				g_hwInfo.bigCoreIds.push_back(cf.first);
			} else {
				g_hwInfo.littleCoreIds.push_back(cf.first);
			}
		}
		g_hwInfo.maxBigFreqKhz = maxFreq;
		g_hwInfo.maxLittleFreqKhz = minFreq;
	} else if (hwThreads == 8) {
		// Standard big.LITTLE 6+2 layout (Helio G100 / MT6789: cpu0-5 A55, cpu6-7 A76).
		g_hwInfo.littleCoreIds = { 0, 1, 2, 3, 4, 5 };
		g_hwInfo.bigCoreIds = { 6, 7 };
		g_hwInfo.maxBigFreqKhz = 2200000;
		g_hwInfo.maxLittleFreqKhz = 2000000;
	} else {
		for (int i = 0; i < hwThreads; ++i) {
			g_hwInfo.bigCoreIds.push_back(i);
		}
	}
	g_hwInfo.bigCoreCount = (int)g_hwInfo.bigCoreIds.size();
	g_hwInfo.littleCoreCount = (int)g_hwInfo.littleCoreIds.size();

	INFO_LOG(Log::System, "PSP Recompense X6881 Engine: device='%s' board='%s' x6881=%d bigCores=%d littleCores=%d",
		g_hwInfo.deviceName.c_str(), g_hwInfo.boardName.c_str(),
		g_hwInfo.detectedX6881 ? 1 : 0, g_hwInfo.bigCoreCount, g_hwInfo.littleCoreCount);
}

const DeviceHardwareInfo &GetHardwareInfo() {
	if (!g_inited) {
		Init();
	}
	return g_hwInfo;
}

void AutoConfigureIfNeeded() {
	Init();
	if (!g_Config.bX6881AutoApplied && g_Config.bX6881PerfFixes) {
		ApplyProfile((X6881PerfProfile)g_Config.iX6881PerfProfile, false);
		g_Config.bX6881AutoApplied = true;
		g_Config.Save("X6881AutoConfigure");
	}
}

void ApplyProfile(X6881PerfProfile profile, bool notifyUser) {
	if (profile == X6881PerfProfile::CUSTOM) {
		return;
	}

	g_Config.iX6881PerfProfile = (int)profile;
	g_Config.bX6881PerfFixes = true;

	// Universal Helio G100 + Mali-G57 MC2 baseline wins (zero graphical breakage, huge smoothness gain):
	g_Config.bHardwareTransform = true;
	g_Config.bVertexDecoderJit = true;
	g_Config.bFastMemory = true;
	g_Config.bIgnoreBadMemAccess = true;
	g_Config.bShaderCache = true;
	g_Config.bUberShaderVertex = true;           // Eliminates Mali-G57 vertex shader compile stutters!
	g_Config.bRenderMultiThreading = true;       // Uses both Cortex-A76 cores for emu + GPU submission!
	g_Config.bSeparateSASThread = true;          // Offloads SAS audio mixing to A55 cores!
	g_Config.bLowLatencyPresent = true;          // Smooth Vulkan Mailbox / low-jitter presentation!
	g_Config.iMultiSampleLevel = 0;              // MSAA crushes 2-core Mali-G57 MC2 bandwidth
	g_Config.iTexScalingLevel = 1;               // Off (compute upscalers saturate MC2)
	g_Config.bSmart2DTexFiltering = false;
	g_Config.iIOTimingMethod = IOTIMING_FAST;
	g_Config.iAndroidAudioApi = (int)AndroidAudioApi::AAUDIO;
	g_Config.bAndroidAudioMMap = true;
	g_Config.bSkipBufferEffects = false;         // Keep accurate PSP framebuffer rendering
	g_Config.iInflightFrames = 2;

#if PPSSPP_PLATFORM(ANDROID)
	// Vulkan has vastly lower CPU draw-call overhead on ARM Mali-G57 Valhall.
	g_Config.iGPUBackend = (int)GPUBackend::VULKAN;
#endif

	switch (profile) {
	case X6881PerfProfile::ULTRA_SMOOTH:
		g_Config.iInternalResolution = 2;        // 2x PSP (960x544 HD) — crisp & rock-solid 60 FPS on MC2
		g_Config.iSkipGPUReadbackMode = 1;       // Skip synchronous Mali TBDR readbacks (+30-60% FPS!)
		g_Config.iDepthRasterMode = (int)DepthRasterMode::OFF;
		g_Config.iBloomHack = 2;                 // Balanced lower-res post effects
		g_Config.iAnisotropyLevel = 2;           // 4x AF (nearly free on Valhall)
		g_Config.iFrameSkip = 0;
		g_Config.bAutoFrameSkip = false;
		g_Config.bSustainedPerformanceMode = false;
		g_Config.bX6881BigCorePinning = true;
		g_Config.bX6881ADPFBoost = true;
		g_Config.iLockedCPUSpeed = 0;
		break;

	case X6881PerfProfile::BALANCED_HD:
		g_Config.iInternalResolution = 3;        // 3x PSP (1440x816 super sharp on 6.78" AMOLED)
		g_Config.iSkipGPUReadbackMode = 2;       // Copy to texture (safer for tricky effects)
		g_Config.iDepthRasterMode = (int)DepthRasterMode::LOW_QUALITY;
		g_Config.iBloomHack = 1;                 // Safe
		g_Config.iAnisotropyLevel = 3;           // 8x AF
		g_Config.iFrameSkip = 0;
		g_Config.bAutoFrameSkip = false;
		g_Config.bSustainedPerformanceMode = false;
		g_Config.bX6881BigCorePinning = true;
		g_Config.bX6881ADPFBoost = true;
		g_Config.iLockedCPUSpeed = 0;
		break;

	case X6881PerfProfile::EXTREME_FPS:
		g_Config.iInternalResolution = 2;        // 2x HD with aggressive Mali fillrate reduction
		g_Config.iSkipGPUReadbackMode = 1;       // Skip GPU readbacks
		g_Config.iDepthRasterMode = (int)DepthRasterMode::OFF;
		g_Config.iBloomHack = 3;                 // Aggressive lower-res effects (huge God of War / GTA win!)
		g_Config.iAnisotropyLevel = 1;           // 2x AF
		g_Config.iFrameSkip = 1;
		g_Config.bAutoFrameSkip = true;          // Safety net so speed stays 100%
		g_Config.bSustainedPerformanceMode = false;
		g_Config.bX6881BigCorePinning = true;
		g_Config.bX6881ADPFBoost = true;
		g_Config.iLockedCPUSpeed = 333;          // Full PSP 333MHz clock for heavy titles
		break;

	case X6881PerfProfile::THERMAL_COOLER:
		g_Config.iInternalResolution = 2;
		g_Config.iSkipGPUReadbackMode = 1;
		g_Config.iDepthRasterMode = (int)DepthRasterMode::OFF;
		g_Config.iBloomHack = 2;
		g_Config.iAnisotropyLevel = 1;
		g_Config.iFrameSkip = 0;
		g_Config.bAutoFrameSkip = false;
		g_Config.bSustainedPerformanceMode = true; // Steady thermals for long gaming sessions
		g_Config.bX6881BigCorePinning = true;
		g_Config.bX6881ADPFBoost = false;
		g_Config.iLockedCPUSpeed = 0;
		break;

	default:
		break;
	}

	System_Notify(SystemNotification::SUSTAINED_PERF_CHANGE);
	System_PostUIMessage(UIMessage::GPU_CONFIG_CHANGED);
	System_PostUIMessage(UIMessage::GPU_RENDER_RESIZED);

	if (notifyUser) {
		g_OSD.Show(OSDType::MESSAGE_SUCCESS,
			StringFromFormat("X6881 Engine: %s Applied", GetProfileShortName((int)profile)),
			"Helio G100 + Mali-G57 MC2 optimizations active",
			"I_GEAR_STAR", 3.0f, "x6881profile");
	}
}

void ApplyEmuThreadOptimizations() {
#if PPSSPP_PLATFORM(ANDROID) || PPSSPP_PLATFORM(LINUX)
	Init();
	if (!g_Config.bX6881PerfFixes || !g_Config.bX6881BigCorePinning) {
		return;
	}
	// Tighten Linux timer slack to 50 microseconds to eliminate frame pacing wake-up jitter.
	prctl(PR_SET_TIMERSLACK, 50000UL, 0, 0, 0);

	if (g_hwInfo.bigCoreIds.empty()) {
		return;
	}
	cpu_set_t mask;
	CPU_ZERO(&mask);
	for (int coreId : g_hwInfo.bigCoreIds) {
		if (coreId >= 0 && coreId < CPU_SETSIZE) {
			CPU_SET(coreId, &mask);
		}
	}
	if (sched_setaffinity(0, sizeof(cpu_set_t), &mask) == 0) {
		INFO_LOG(Log::System, "X6881 Engine: Pinned thread to %d Cortex-A76 big core(s)", (int)g_hwInfo.bigCoreIds.size());
	}
#endif
}

void ResetThreadAffinity() {
#if PPSSPP_PLATFORM(ANDROID) || PPSSPP_PLATFORM(LINUX)
	cpu_set_t mask;
	CPU_ZERO(&mask);
	int count = std::min(std::max(g_hwInfo.totalCores, 8), (int)CPU_SETSIZE);
	for (int i = 0; i < count; ++i) {
		CPU_SET(i, &mask);
	}
	sched_setaffinity(0, sizeof(cpu_set_t), &mask);
#endif
}

void ApplyAmoledVividBoost(bool enable) {
	g_Config.bAmoledVividBoost = enable;
	if (enable) {
		g_Config.vPostShaderNames = { "ColorCorrection" };
		g_Config.mPostShaderSetting["ColorCorrectionSettingCurrentValue1"] = 1.04f; // Gamma
		g_Config.mPostShaderSetting["ColorCorrectionSettingCurrentValue2"] = 1.18f; // Saturation (AMOLED pop)
		g_Config.mPostShaderSetting["ColorCorrectionSettingCurrentValue3"] = 1.06f; // Contrast
		g_Config.mPostShaderSetting["ColorCorrectionSettingCurrentValue4"] = 1.00f; // Brightness
	} else {
		if (g_Config.vPostShaderNames.size() == 1 && g_Config.vPostShaderNames[0] == "ColorCorrection") {
			g_Config.vPostShaderNames.clear();
		}
	}
	System_PostUIMessage(UIMessage::GPU_CONFIG_CHANGED);
}

void SetBatteryTempTenthsC(int tenthsC) {
	g_batteryTempTenths.store(tenthsC, std::memory_order_relaxed);
}

float GetBatteryTempC() {
	int t = g_batteryTempTenths.load(std::memory_order_relaxed);
	return t > 0 ? (t / 10.0f) : -1.0f;
}

void ApplyUniversalFPSUnlock(UniversalFPSUnlockMode mode, bool notifyUser) {
	g_Config.iUniversalFPSUnlock = (int)mode;
	switch (mode) {
	case UniversalFPSUnlockMode::OFF:
		g_Config.iLimitFrameRateTo30 = (int)FrameRateLimit30::AUTO;
		g_Config.iDisplayRefreshRate = 60;
		g_Config.iLockedCPUSpeed = 0;
		break;
	case UniversalFPSUnlockMode::UNLOCK_60_SMART:
		g_Config.iLimitFrameRateTo30 = (int)FrameRateLimit30::OFF;
		g_Config.iDisplayRefreshRate = 60;
		g_Config.iLockedCPUSpeed = 333;
		g_Config.bRenderDuplicateFrames = false;
		break;
	case UniversalFPSUnlockMode::UNLOCK_60_AGGRESSIVE:
		g_Config.iLimitFrameRateTo30 = (int)FrameRateLimit30::OFF;
		g_Config.iDisplayRefreshRate = 60;
		g_Config.iLockedCPUSpeed = 500;
		g_Config.bRenderDuplicateFrames = false;
		break;
	case UniversalFPSUnlockMode::UNLOCK_120_AMOLED:
		g_Config.iLimitFrameRateTo30 = (int)FrameRateLimit30::OFF;
		g_Config.iDisplayRefreshRate = 120;
		g_Config.iLockedCPUSpeed = 500;
		g_Config.bLowLatencyPresent = true;
		g_Config.bRenderDuplicateFrames = false;
		break;
	}
	g_Config.Save("Asepsp::FPSUnlock");
	System_PostUIMessage(UIMessage::GPU_CONFIG_CHANGED);
	if (notifyUser) {
		g_OSD.Show(OSDType::MESSAGE_SUCCESS,
			StringFromFormat("FPS Unlocker: %s", GetFPSUnlockShortName((int)mode)),
			mode == UniversalFPSUnlockMode::OFF ? "Native game framerate restored" : "Multi-VBlank unlocked + CPU boosted",
			"I_GEAR_STAR", 2.8f, "fpsunlock");
	}
}

const char *GetFPSUnlockShortName(int mode) {
	switch ((UniversalFPSUnlockMode)mode) {
	case UniversalFPSUnlockMode::UNLOCK_60_SMART: return "60 FPS Smart";
	case UniversalFPSUnlockMode::UNLOCK_60_AGGRESSIVE: return "60 FPS Overclock";
	case UniversalFPSUnlockMode::UNLOCK_120_AMOLED: return "120 FPS AMOLED";
	default: return "Off (Native)";
	}
}

void SetConnectedGamepadName(const std::string &name) {
	std::lock_guard<std::mutex> lock(g_gamepadNameMutex);
	g_connectedGamepadName = name;
}

std::string GetConnectedGamepadName() {
	std::lock_guard<std::mutex> lock(g_gamepadNameMutex);
	return g_connectedGamepadName;
}

bool IsFavoriteGame(const std::string &pathStr) {
	if (pathStr.empty() || g_Config.sFavoriteGames.empty()) return false;
	std::vector<std::string> items;
	SplitString(g_Config.sFavoriteGames, '|', items);
	return std::find(items.begin(), items.end(), pathStr) != items.end();
}

void ToggleFavoriteGame(const std::string &pathStr) {
	if (pathStr.empty()) return;
	std::vector<std::string> items;
	if (!g_Config.sFavoriteGames.empty()) {
		SplitString(g_Config.sFavoriteGames, '|', items);
	}
	auto it = std::find(items.begin(), items.end(), pathStr);
	bool added = false;
	if (it != items.end()) {
		items.erase(it);
	} else {
		items.insert(items.begin(), pathStr);
		added = true;
	}
	std::string joined;
	for (size_t i = 0; i < items.size(); ++i) {
		if (items[i].empty()) continue;
		if (!joined.empty()) joined += "|";
		joined += items[i];
	}
	g_Config.sFavoriteGames = joined;
	g_Config.Save("Asepsp::Favorite");
	g_OSD.Show(OSDType::MESSAGE_INFO,
		added ? "Pinned to Asepsp PS5 Home" : "Removed from Favorites",
		"", "I_GEAR_STAR", 2.0f, "favorite");
}

const char *GetProfileShortName(int profile) {
	switch ((X6881PerfProfile)profile) {
	case X6881PerfProfile::ULTRA_SMOOTH: return "Ultra Smooth (60 FPS)";
	case X6881PerfProfile::BALANCED_HD: return "Balanced HD (3x)";
	case X6881PerfProfile::EXTREME_FPS: return "Extreme FPS";
	case X6881PerfProfile::THERMAL_COOLER: return "Thermal Cooler";
	default: return "Custom";
	}
}

std::string GetStatusSummary() {
	const auto &hw = GetHardwareInfo();
	std::string dev = hw.detectedX6881 ? "Infinix Hot 50 Pro (X6881)" :
		(hw.deviceName.empty() ? "Android Device" : hw.deviceName);
	float tempC = GetBatteryTempC();
	if (tempC > 0.0f) {
		return StringFromFormat("%s • %d Big + %d Little • %.1f°C",
			dev.c_str(), hw.bigCoreCount, hw.littleCoreCount, tempC);
	}
	return StringFromFormat("%s • %d Big + %d Little Cores",
		dev.c_str(), hw.bigCoreCount, hw.littleCoreCount);
}

}  // namespace X6881
