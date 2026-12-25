/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "../../src/hid_reports.h"

static void test_keyboard_report_press_and_release(void)
{
	uint8_t report[HID_KEYBOARD_REPORT_SIZE] = { 0xff };

	hid_keyboard_report_set(report, 0x02, 0x04);
	assert(report[0] == 0x02); /* modifier */
	assert(report[1] == 0x00); /* reserved */
	assert(report[2] == 0x04); /* key usage */
	for (unsigned int i = 3; i < HID_KEYBOARD_REPORT_SIZE; i++) {
		assert(report[i] == 0x00);
	}

	hid_keyboard_report_set(report, 0, 0);
	for (unsigned int i = 0; i < HID_KEYBOARD_REPORT_SIZE; i++) {
		assert(report[i] == 0x00);
	}
}

static void test_mouse_report_fields(void)
{
	uint8_t report[HID_MOUSE_REPORT_SIZE];

	hid_mouse_report_set(report, 0x05, 5, -2, 1);
	assert(report[0] == 0x05); /* buttons */
	assert(report[1] == 5);    /* X */
	assert(report[2] == (uint8_t)-2); /* signed Y, encoded as a byte */
	assert(report[3] == 1);    /* wheel */

	hid_mouse_report_set(report, 0, 0, 0, 0);
	for (unsigned int i = 0; i < HID_MOUSE_REPORT_SIZE; i++) {
		assert(report[i] == 0x00);
	}
}

int main(void)
{
	test_keyboard_report_press_and_release();
	test_mouse_report_fields();
	puts("HID report tests passed");
	return 0;
}
