#include "UI/TouchPresets.h"

#include <cstdio>
#include <string>

#include "Common/Data/Format/IniFile.h"
#include "Common/File/FileUtil.h"
#include "Common/File/Path.h"
#include "Common/StringUtils.h"
#include "Common/System/OSD.h"
#include "Core/Config.h"
#include "Core/System.h"
#include "UI/GamepadEmu.h"

namespace TouchPresets {

const char *GetPresetName(TouchLayoutPreset preset) {
	switch (preset) {
	case TouchLayoutPreset::STANDARD_PS5: return "Standard Ergonomic (PS5)";
	case TouchLayoutPreset::CLAW_4FINGER: return "4-Finger Claw Pro";
	case TouchLayoutPreset::FIGHTING_ARCADE: return "Fighting Arcade";
	case TouchLayoutPreset::RACING_DRIVING: return "Racing & Driving";
	case TouchLayoutPreset::RPG_RELAXED: return "RPG Relaxed";
	case TouchLayoutPreset::GAMEPAD_MINIMAL: return "Gamepad Minimal";
	default: return "Standard Ergonomic (PS5)";
	}
}

static void SetPos(ConfigTouchPos &p, float x, float y, float scale, bool show = true) {
	p.x = x;
	p.y = y;
	p.scale = scale;
	p.show = show;
}

void ApplyPreset(TouchControlConfig *config, TouchLayoutPreset preset, DeviceOrientation orientation, float xres, float yres, bool notifyUser) {
	if (!config) {
		return;
	}
	g_Config.iTouchLayoutPreset = (int)preset;

	// Start clean from PPSSPP's orientation-safe baseline so all custom buttons stay valid.
	config->ResetLayout();
	InitPadLayout(config, orientation, xres > 1.0f ? xres : 960.0f, yres > 1.0f ? yres : 540.0f);

	const bool portrait = orientation == DeviceOrientation::Portrait;
	config->bShowTouchCircle = true;
	config->bShowTouchCross = true;
	config->bShowTouchTriangle = true;
	config->bShowTouchSquare = true;

	switch (preset) {
	case TouchLayoutPreset::STANDARD_PS5:
		// Balanced PS5-inspired ergonomic arc tailored for tall 20:9 AMOLED screens (X6881).
		if (!portrait) {
			SetPos(config->touchDpad, 0.115f, 0.52f, 1.12f, true);
			SetPos(config->touchAnalogStick, 0.225f, 0.77f, 1.15f, true);
			SetPos(config->touchActionButtonCenter, 0.875f, 0.64f, 1.14f, true);
			SetPos(config->touchLKey, 0.085f, 0.18f, 1.18f, true);
			SetPos(config->touchRKey, 0.915f, 0.18f, 1.18f, true);
			SetPos(config->touchSelectKey, 0.44f, 0.91f, 1.00f, true);
			SetPos(config->touchStartKey, 0.56f, 0.91f, 1.00f, true);
			SetPos(config->touchFastForwardKey, 0.34f, 0.91f, 0.95f, true);
			SetPos(config->touchPauseKey, 0.50f, 0.075f, 0.92f, true);
			config->fActionButtonSpacing = 1.08f;
			config->fDpadSpacing = 1.05f;
		}
		break;

	case TouchLayoutPreset::CLAW_4FINGER:
		// Top-index L & R triggers + elevated thumb arc for God of War, Monster Hunter, FPS!
		if (!portrait) {
			SetPos(config->touchLKey, 0.14f, 0.13f, 1.38f, true);
			SetPos(config->touchRKey, 0.86f, 0.13f, 1.38f, true);
			SetPos(config->touchAnalogStick, 0.135f, 0.72f, 1.24f, true);
			SetPos(config->touchDpad, 0.255f, 0.44f, 1.05f, true);
			SetPos(config->touchActionButtonCenter, 0.865f, 0.62f, 1.24f, true);
			SetPos(config->touchSelectKey, 0.44f, 0.92f, 0.95f, true);
			SetPos(config->touchStartKey, 0.56f, 0.92f, 0.95f, true);
			SetPos(config->touchFastForwardKey, 0.34f, 0.92f, 0.92f, true);
			SetPos(config->touchPauseKey, 0.50f, 0.07f, 0.90f, true);
			config->fActionButtonSpacing = 1.15f;
			config->fDpadSpacing = 1.02f;
		} else {
			SetPos(config->touchLKey, 0.14f, 0.54f, 1.25f, true);
			SetPos(config->touchRKey, 0.86f, 0.54f, 1.25f, true);
		}
		break;

	case TouchLayoutPreset::FIGHTING_ARCADE:
		// Oversized precision D-Pad & face buttons for Tekken 6, DBZ Shin Budokai, Street Fighter!
		if (!portrait) {
			SetPos(config->touchDpad, 0.145f, 0.65f, 1.34f, true);
			SetPos(config->touchAnalogStick, 0.275f, 0.82f, 0.92f, true);
			SetPos(config->touchActionButtonCenter, 0.855f, 0.64f, 1.34f, true);
			SetPos(config->touchLKey, 0.095f, 0.20f, 1.22f, true);
			SetPos(config->touchRKey, 0.905f, 0.20f, 1.22f, true);
			SetPos(config->touchSelectKey, 0.44f, 0.92f, 0.92f, true);
			SetPos(config->touchStartKey, 0.56f, 0.92f, 0.92f, true);
			SetPos(config->touchFastForwardKey, 0.34f, 0.92f, 0.88f, false);
			SetPos(config->touchPauseKey, 0.50f, 0.07f, 0.88f, true);
			config->fActionButtonSpacing = 1.00f;
			config->fDpadSpacing = 1.06f;
		}
		break;

	case TouchLayoutPreset::RACING_DRIVING:
		// Large precision steering stick on left, prominent L/R brake & gas triggers + big pedals!
		if (!portrait) {
			SetPos(config->touchAnalogStick, 0.145f, 0.68f, 1.38f, true);
			SetPos(config->touchDpad, 0.115f, 0.34f, 0.92f, true);
			SetPos(config->touchActionButtonCenter, 0.865f, 0.66f, 1.22f, true);
			SetPos(config->touchLKey, 0.11f, 0.14f, 1.38f, true);
			SetPos(config->touchRKey, 0.89f, 0.14f, 1.38f, true);
			SetPos(config->touchSelectKey, 0.44f, 0.92f, 0.92f, true);
			SetPos(config->touchStartKey, 0.56f, 0.92f, 0.92f, true);
			SetPos(config->touchFastForwardKey, 0.34f, 0.92f, 0.92f, true);
			SetPos(config->touchPauseKey, 0.50f, 0.07f, 0.88f, true);
			config->fActionButtonSpacing = 1.14f;
		}
		break;

	case TouchLayoutPreset::RPG_RELAXED:
		// Comfortable low thumb zone for Persona 3 Portable, Final Fantasy, Crisis Core!
		if (!portrait) {
			SetPos(config->touchAnalogStick, 0.13f, 0.78f, 1.18f, true);
			SetPos(config->touchDpad, 0.12f, 0.48f, 1.05f, true);
			SetPos(config->touchActionButtonCenter, 0.87f, 0.72f, 1.18f, true);
			SetPos(config->touchLKey, 0.08f, 0.22f, 1.05f, true);
			SetPos(config->touchRKey, 0.92f, 0.22f, 1.05f, true);
			SetPos(config->touchSelectKey, 0.44f, 0.92f, 0.92f, true);
			SetPos(config->touchStartKey, 0.56f, 0.92f, 0.92f, true);
			SetPos(config->touchFastForwardKey, 0.68f, 0.91f, 1.08f, true);
			SetPos(config->touchPauseKey, 0.50f, 0.07f, 0.88f, true);
			config->fActionButtonSpacing = 1.04f;
		}
		break;

	case TouchLayoutPreset::GAMEPAD_MINIMAL:
		// Clean HUD when playing with a DualSense / Bluetooth controller!
		config->bShowTouchCircle = false;
		config->bShowTouchCross = false;
		config->bShowTouchTriangle = false;
		config->bShowTouchSquare = false;
		config->touchDpad.show = false;
		config->touchAnalogStick.show = false;
		config->touchRightAnalogStick.show = false;
		config->touchLKey.show = false;
		config->touchRKey.show = false;
		config->touchStartKey.show = false;
		config->touchSelectKey.show = false;
		config->touchHomeKey.show = false;
		SetPos(config->touchFastForwardKey, 0.44f, 0.07f, 0.85f, true);
		SetPos(config->touchPauseKey, 0.56f, 0.07f, 0.88f, true);
		break;
	}

	g_Config.Save("TouchPresets::ApplyPreset");
	if (notifyUser) {
		g_OSD.Show(OSDType::MESSAGE_SUCCESS,
			StringFromFormat("Layout Preset: %s", GetPresetName(preset)),
			"", "I_CONTROLLER", 2.5f, "touchpreset");
	}
}

static Path GetSlotPath(DeviceOrientation orientation, int slotIndex) {
	const char *orient = orientation == DeviceOrientation::Portrait ? "portrait" : "landscape";
	return GetSysDirectory(DIRECTORY_SYSTEM) / StringFromFormat("recompense_touch_%s_slot%d.ini", orient, slotIndex);
}

static void WritePos(Section *s, const char *name, const ConfigTouchPos &p) {
	s->Set(StringFromFormat("%sX", name), p.x);
	s->Set(StringFromFormat("%sY", name), p.y);
	s->Set(StringFromFormat("%sScale", name), p.scale);
	s->Set(StringFromFormat("%sShow", name), p.show);
}

static void ReadPos(const Section *s, const char *name, ConfigTouchPos &p) {
	s->Get(StringFromFormat("%sX", name), &p.x);
	s->Get(StringFromFormat("%sY", name), &p.y);
	s->Get(StringFromFormat("%sScale", name), &p.scale);
	s->Get(StringFromFormat("%sShow", name), &p.show);
}

bool SaveCustomSlot(const TouchControlConfig &config, DeviceOrientation orientation, int slotIndex) {
	IniFile ini;
	Section *s = ini.GetOrCreateSection("TouchLayout");
	WritePos(s, "Action", config.touchActionButtonCenter);
	WritePos(s, "Dpad", config.touchDpad);
	WritePos(s, "Start", config.touchStartKey);
	WritePos(s, "Select", config.touchSelectKey);
	WritePos(s, "Home", config.touchHomeKey);
	WritePos(s, "FastForward", config.touchFastForwardKey);
	WritePos(s, "Pause", config.touchPauseKey);
	WritePos(s, "L", config.touchLKey);
	WritePos(s, "R", config.touchRKey);
	WritePos(s, "Analog", config.touchAnalogStick);
	WritePos(s, "RightAnalog", config.touchRightAnalogStick);
	s->Set("ShowCircle", config.bShowTouchCircle);
	s->Set("ShowCross", config.bShowTouchCross);
	s->Set("ShowTriangle", config.bShowTouchTriangle);
	s->Set("ShowSquare", config.bShowTouchSquare);
	s->Set("ActionSpacing", config.fActionButtonSpacing);
	s->Set("DpadSpacing", config.fDpadSpacing);
	s->Set("ButtonStyle", g_Config.iTouchButtonStyle);
	s->Set("ButtonAccent", g_Config.iTouchButtonAccent);

	Path path = GetSlotPath(orientation, slotIndex);
	bool ok = ini.Save(path);
	if (ok) {
		g_OSD.Show(OSDType::MESSAGE_SUCCESS,
			StringFromFormat("Saved Custom Layout to Slot %d", slotIndex),
			"", "I_FILE_SAVE", 2.5f, "touchslot");
	}
	return ok;
}

bool LoadCustomSlot(TouchControlConfig *config, DeviceOrientation orientation, int slotIndex) {
	if (!config) return false;
	Path path = GetSlotPath(orientation, slotIndex);
	IniFile ini;
	if (!ini.Load(path)) {
		g_OSD.Show(OSDType::MESSAGE_WARNING,
			StringFromFormat("Custom Slot %d is empty", slotIndex),
			"Save a custom layout first", "I_CONTROLLER", 2.5f, "touchslot");
		return false;
	}
	Section *s = ini.GetOrCreateSection("TouchLayout");
	ReadPos(s, "Action", config->touchActionButtonCenter);
	ReadPos(s, "Dpad", config->touchDpad);
	ReadPos(s, "Start", config->touchStartKey);
	ReadPos(s, "Select", config->touchSelectKey);
	ReadPos(s, "Home", config->touchHomeKey);
	ReadPos(s, "FastForward", config->touchFastForwardKey);
	ReadPos(s, "Pause", config->touchPauseKey);
	ReadPos(s, "L", config->touchLKey);
	ReadPos(s, "R", config->touchRKey);
	ReadPos(s, "Analog", config->touchAnalogStick);
	ReadPos(s, "RightAnalog", config->touchRightAnalogStick);
	s->Get("ShowCircle", &config->bShowTouchCircle);
	s->Get("ShowCross", &config->bShowTouchCross);
	s->Get("ShowTriangle", &config->bShowTouchTriangle);
	s->Get("ShowSquare", &config->bShowTouchSquare);
	s->Get("ActionSpacing", &config->fActionButtonSpacing);
	s->Get("DpadSpacing", &config->fDpadSpacing);
	s->Get("ButtonStyle", &g_Config.iTouchButtonStyle);
	s->Get("ButtonAccent", &g_Config.iTouchButtonAccent);

	g_Config.Save("TouchPresets::LoadCustomSlot");
	g_OSD.Show(OSDType::MESSAGE_SUCCESS,
		StringFromFormat("Loaded Custom Layout Slot %d", slotIndex),
		"", "I_CONTROLLER", 2.5f, "touchslot");
	return true;
}

bool HasCustomSlot(DeviceOrientation orientation, int slotIndex) {
	return File::Exists(GetSlotPath(orientation, slotIndex));
}

}  // namespace TouchPresets
