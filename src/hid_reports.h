/* SPDX-License-Identifier: Apache-2.0 */
#ifndef USB_MOCK_HID_REPORTS_H_
#define USB_MOCK_HID_REPORTS_H_

#include <stdint.h>

#define HID_KEYBOARD_REPORT_SIZE 8
#define HID_MOUSE_REPORT_SIZE 4

/* Build the boot-keyboard report used by the USB keyboard interface. */
static inline void hid_keyboard_report_set(uint8_t report[HID_KEYBOARD_REPORT_SIZE],
					   uint8_t modifiers, uint8_t key)
{
	for (unsigned int i = 0; i < HID_KEYBOARD_REPORT_SIZE; i++) {
		report[i] = 0;
	}
	report[0] = modifiers;
	report[2] = key;
}

/* Build buttons, X, Y, and wheel fields for the four-byte mouse report. */
static inline void hid_mouse_report_set(uint8_t report[HID_MOUSE_REPORT_SIZE],
					uint8_t buttons, int8_t x, int8_t y,
					int8_t wheel)
{
	report[0] = buttons;
	report[1] = (uint8_t)x;
	report[2] = (uint8_t)y;
	report[3] = (uint8_t)wheel;
}

#endif /* USB_MOCK_HID_REPORTS_H_ */
