#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "Core/ConfigValues.h"

namespace X6881 {

struct DeviceHardwareInfo {
	bool detectedX6881 = false;
	bool detectedHelioG100 = false;
	bool detectedMaliG57 = false;
	std::string deviceName;
	std::string boardName;
	int totalCores = 0;
	int bigCoreCount = 0;
	int littleCoreCount = 0;
	std::vector<int> bigCoreIds;
	std::vector<int> littleCoreIds;
	int maxBigFreqKhz = 0;
	int maxLittleFreqKhz = 0;
};

// Probes CPU topology & Android model properties once (safe, unprivileged).
void Init();
const DeviceHardwareInfo &GetHardwareInfo();

// Automatically applies X6881 defaults on first launch if enabled/detected.
void AutoConfigureIfNeeded();

// Applies a full Mali-G57 MC2 + Helio G100 optimization profile to g_Config.
void ApplyProfile(X6881PerfProfile profile, bool notifyUser = true);

// Pins the calling thread (EmuThread / RenderThread) to the Cortex-A76 big cores
// and tightens Linux timer slack for rock-solid 60fps frame pacing.
void ApplyEmuThreadOptimizations();

// Restores unrestricted affinity when big-core pinning is toggled off.
void ResetThreadAffinity();

// Enables/disables the AMOLED Vivid Color post-shader preset.
void ApplyAmoledVividBoost(bool enable);

// Live Android battery temperature in tenths of a degree C (e.g. 345 = 34.5 C), or -1 if unavailable.
void SetBatteryTempTenthsC(int tenthsC);
float GetBatteryTempC();

// Returns a clean summary string for the Settings / Control Center HUD.
std::string GetStatusSummary();
const char *GetProfileShortName(int profile);

}  // namespace X6881
