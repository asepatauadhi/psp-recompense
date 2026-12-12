#pragma once

#include "Common/System/Display.h"
#include "Core/ConfigValues.h"

struct TouchControlConfig;

namespace TouchPresets {

// Applies one of the 6 curated ergonomic layout presets (dynamically sized for screen aspect ratio).
void ApplyPreset(TouchControlConfig *config, TouchLayoutPreset preset, DeviceOrientation orientation, float xres, float yres, bool notifyUser = true);

// Saves the current touch control layout to a persistent custom user slot (slotIndex: 1..3).
bool SaveCustomSlot(const TouchControlConfig &config, DeviceOrientation orientation, int slotIndex);

// Loads a saved custom user layout slot (slotIndex: 1..3).
bool LoadCustomSlot(TouchControlConfig *config, DeviceOrientation orientation, int slotIndex);

bool HasCustomSlot(DeviceOrientation orientation, int slotIndex);
const char *GetPresetName(TouchLayoutPreset preset);

}  // namespace TouchPresets
