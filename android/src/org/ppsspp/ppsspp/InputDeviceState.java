package org.ppsspp.ppsspp;

import android.util.Log;
import android.view.InputDevice;
import android.view.InputDevice.MotionRange;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.util.Set;
import java.util.HashSet;


public class InputDeviceState {
	private static final String TAG = "InputDeviceState";

	private final int deviceId;

	private final InputDevice mDevice;
	private final int[] mAxes;
	private final float[] mAxisPrevValue;

	// Buffers for the native calls.
	private final int[] mAxisIds;
	private final float[] mValues;

	private final int sources;

	private final Set<Integer> pressedKeys = new HashSet<>();


	InputDevice getDevice() {
		return mDevice;
	}

	final int getDeviceId() {
		return deviceId;
	}

	static void logAdvanced(InputDevice device) {
		Log.i(TAG, "Vendor ID:" + device.getVendorId() + " productId: " + device.getProductId() + " sources: " + String.format("%08x", device.getSources()));
	}

	public String getDebugString() {
		StringBuilder str = new StringBuilder(mDevice.getName() + " sources: " + String.format("%08x", sources) + "\n  classes: ");

		String[] classes = { "BUTTON ", "POINTER ", "TRACKBALL ", "POSITION ", "JOYSTICK " };
		for (int i = 0; i < 5; i++) {
			if ((sources & (1 << i)) != 0) {
				str.append(classes[i]);
			}
		}
		str.append("\n  ");

		// Check the full identifications.
		if ((sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD) {
			str.append("GAMEPAD ");
		}

		if ((sources & InputDevice.SOURCE_KEYBOARD) == InputDevice.SOURCE_KEYBOARD) {
			str.append("KEYBOARD");
			if (mDevice.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC) {
				str.append("(alpha) ");
			} else {
				str.append(" ");
			}
		}

		if ((sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
			str.append("JOYSTICK ");
		}
		if ((sources & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD) {
			str.append("DPAD ");
		}
		if ((sources & InputDevice.SOURCE_HDMI) == InputDevice.SOURCE_HDMI) {
			// what?
			str.append("HDMI ");
		}
		if ((sources & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE) {
			str.append("MOUSE ");
		}
		if ((sources & InputDevice.SOURCE_MOUSE_RELATIVE) == InputDevice.SOURCE_MOUSE_RELATIVE) {
			str.append("MOUSE_RELATIVE ");
		}
		if ((sources & InputDevice.SOURCE_ROTARY_ENCODER) == InputDevice.SOURCE_ROTARY_ENCODER) {
			str.append("ROTARY_ENCODER ");
		}
		if ((sources & InputDevice.SOURCE_STYLUS) == InputDevice.SOURCE_STYLUS) {
			str.append("STYLUS ");
		}
		if ((sources & InputDevice.SOURCE_TOUCHPAD) == InputDevice.SOURCE_TOUCHPAD) {
			str.append("TOUCHPAD ");
		}
		if ((sources & InputDevice.SOURCE_TOUCHSCREEN) == InputDevice.SOURCE_TOUCHSCREEN) {
			str.append("TOUCHSCREEN ");
		}
		if ((sources & InputDevice.SOURCE_TOUCH_NAVIGATION) == InputDevice.SOURCE_TOUCH_NAVIGATION) {
			str.append("TOUCH_NAVIGATION ");
		}
		if ((sources & InputDevice.SOURCE_BLUETOOTH_STYLUS) == InputDevice.SOURCE_BLUETOOTH_STYLUS) {
			str.append("BLUETOOTH_STYLUS ");
		}
		str.append("\n");
		return str.toString();
	}

	public static boolean inputSourceIsJoystick(int source) {
		return (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK ||
				(source & InputDevice.SOURCE_CLASS_JOYSTICK) != 0 ||
				(source & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD ||
				(source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
	}

	public static boolean isGamepadKeyEvent(KeyEvent event) {
		if (event == null) return false;
		if (KeyEvent.isGamepadButton(event.getKeyCode())) return true;
		int src = event.getSource();
		if (inputSourceIsJoystick(src)) return true;
		InputDevice dev = event.getDevice();
		if (dev != null && inputSourceIsJoystick(dev.getSources())) {
			int kc = event.getKeyCode();
			if (kc == KeyEvent.KEYCODE_DPAD_UP || kc == KeyEvent.KEYCODE_DPAD_DOWN ||
				kc == KeyEvent.KEYCODE_DPAD_LEFT || kc == KeyEvent.KEYCODE_DPAD_RIGHT ||
				kc == KeyEvent.KEYCODE_DPAD_CENTER || kc == KeyEvent.KEYCODE_ENTER) {
				return true;
			}
		}
		return false;
	}

	public InputDeviceState(InputDevice device, boolean fromConnectedNotification) {
		sources = device.getSources();
		// Asepsp Gamepad Detection Fix:
		// Always prioritize GAMEPAD / JOYSTICK / DPAD BEFORE KEYBOARD so generic BT controllers
		// (DualSense, DS4, Xbox, BSP-D3/D8, Gamesir, Ipega, Terios) never get misclassified as a keyboard or mouse!
		if ((sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
			(sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK ||
			(sources & InputDevice.SOURCE_CLASS_JOYSTICK) != 0 ||
			((sources & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD && device.getKeyboardType() != InputDevice.KEYBOARD_TYPE_ALPHABETIC)) {
			this.deviceId = NativeApp.DEVICE_ID_PAD_0;
		} else if ((sources & InputDevice.SOURCE_KEYBOARD) == InputDevice.SOURCE_KEYBOARD && device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC) {
			this.deviceId = NativeApp.DEVICE_ID_KEYBOARD;
		} else if (inputSourceIsJoystick(sources)) {
			this.deviceId = NativeApp.DEVICE_ID_PAD_0;
		} else if ((sources & InputDevice.SOURCE_CLASS_POINTER) == InputDevice.SOURCE_CLASS_POINTER) {
			this.deviceId = NativeApp.DEVICE_ID_MOUSE;
		} else {
			this.deviceId = NativeApp.DEVICE_ID_DEFAULT;
		}

		mDevice = device;
		final int numAxes = device.getMotionRanges().size();

		mAxes = new int[numAxes];
		mAxisPrevValue = new float[numAxes];
		mAxisIds = new int[numAxes];
		mValues = new float[numAxes];

		int i = 0;
		for (MotionRange range : device.getMotionRanges()) {
			mAxes[i++] = range.getAxis();
		}

		Log.i(TAG, "Registering input device with " + numAxes + " axes: " + device.getName() + " mappedId=" + this.deviceId);
		logAdvanced(device);
		// Notify native even on startup / post-registration so already-paired BT/USB controllers auto-bind immediately!
		if (deviceId == NativeApp.DEVICE_ID_PAD_0) {
			NativeApp.setConnectedGamepadName(device.getName() != null ? device.getName() : "Controller");
			NativeApp.sendMessageFromJava("inputDeviceConnectedID", String.valueOf(this.deviceId));
			NativeApp.sendMessageFromJava("inputDeviceConnected", device.getName());
		}
	}

	public void Disconnect() {
		if (deviceId == NativeApp.DEVICE_ID_PAD_0) {
			NativeApp.setConnectedGamepadName("");
			NativeApp.sendMessageFromJava("inputDeviceDisconnectedID", String.valueOf(this.deviceId));
		}
		// Also reset all the buttons and axes.
		for (int value : pressedKeys) {
			NativeApp.keyUp(deviceId, value);
		}
		pressedKeys.clear();
		for (int i = 0; i < mAxes.length; i++) {
			mValues[i] = 0.0f;
		}
		NativeApp.joystickAxis(deviceId, mAxes, mValues, mAxes.length);
	}

	// This is called from dispatchKeyEvent.
	public boolean onKeyDown(KeyEvent event) {
		int keyCode = event.getKeyCode();
		boolean repeat = event.getRepeatCount() > 0;

		if (isInvalidKeyCode(keyCode) && isEventSentByNintendoSwitchLeftJoyCon(event)) {
			int remappedKeyCode = remapNintendoSwitchLeftJoyConKeyCodeFromScanCode(event.getScanCode());
			if (remappedKeyCode != 0) {
				pressedKeys.add(remappedKeyCode);
				// need to pass false for the repeat flag, otherwise pressing two adjacent dpad buttons simultaneously to move diagonally does not work.
				return NativeApp.keyDown(deviceId, remappedKeyCode, false);
			}
		}

		int effectiveDeviceId = KeyEvent.isGamepadButton(keyCode) ? NativeApp.DEVICE_ID_PAD_0 : deviceId;
		if (effectiveDeviceId == NativeApp.DEVICE_ID_PAD_0 && mDevice != null && mDevice.getName() != null) {
			NativeApp.setConnectedGamepadName(mDevice.getName());
		}
		pressedKeys.add(keyCode);
		return NativeApp.keyDown(effectiveDeviceId, keyCode, repeat);
	}

	// This is called from dispatchKeyEvent.
	public boolean onKeyUp(KeyEvent event) {
		int keyCode = event.getKeyCode();

		if (isInvalidKeyCode(keyCode) && isEventSentByNintendoSwitchLeftJoyCon(event)) {
			int remappedKeyCode = remapNintendoSwitchLeftJoyConKeyCodeFromScanCode(event.getScanCode());
			if (remappedKeyCode != 0) {
				pressedKeys.remove(remappedKeyCode);
				return NativeApp.keyUp(deviceId, remappedKeyCode);
			}
		}

		int effectiveDeviceId = KeyEvent.isGamepadButton(keyCode) ? NativeApp.DEVICE_ID_PAD_0 : deviceId;
		pressedKeys.remove(keyCode);
		return NativeApp.keyUp(effectiveDeviceId, keyCode);
	}

	public void onJoystickMotion(MotionEvent event) {
		if (!inputSourceIsJoystick(event.getSource())) {
			Log.i(TAG, "Not a joystick event: source = " + event.getSource());
			return;
		}
		int count = 0;
		for (int i = 0; i < mAxes.length; i++) {
			int axisId = mAxes[i];
			float value = event.getAxisValue(axisId);
			if (value != mAxisPrevValue[i]) {
				mAxisIds[count] = axisId;
				mValues[count] = value;
				count++;
				mAxisPrevValue[i] = value;
			}
		}
		if (count > 0) {
			NativeApp.joystickAxis(NativeApp.DEVICE_ID_PAD_0, mAxisIds, mValues, count);
		}
	}

	private boolean isInvalidKeyCode(int keyCode) {
		return keyCode == 0;
	}

	private boolean isEventSentByNintendoSwitchLeftJoyCon(KeyEvent event) {
		InputDevice device = event.getDevice();
		if (device == null || device.getName() == null) {
			return false;
		}
		return device.getName().contains("Nintendo Switch Left Joy-Con");
	}

	private int remapNintendoSwitchLeftJoyConKeyCodeFromScanCode(int scanCode) {
		switch (scanCode) {
			case 544:
				return KeyEvent.KEYCODE_DPAD_UP;
			case 545:
				return KeyEvent.KEYCODE_DPAD_DOWN;
			case 546:
				return KeyEvent.KEYCODE_DPAD_LEFT;
			case 547:
				return KeyEvent.KEYCODE_DPAD_RIGHT;
			default:
				return 0;
		}
	}
}
