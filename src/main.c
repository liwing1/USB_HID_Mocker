#include <sample_usbd.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/class/hid.h>
#include <zephyr/usb/class/usbd_hid.h>
#include <zephyr/usb/usbd.h>

#include "hid_reports.h"

LOG_MODULE_REGISTER(usb_mock, LOG_LEVEL_INF);

#define ACTION_INTERVAL_MIN_SECONDS 15U
#define ACTION_INTERVAL_MAX_SECONDS 30U
#define MOUSE_THREAD_STACK_SIZE 2048
#define KEYBOARD_THREAD_STACK_SIZE 2048
#define ALT_TAB_THREAD_STACK_SIZE 2048
#define THREAD_PRIORITY 5
#define MIN_MOUSE_DELTA ((CONFIG_USB_MOCK_REFERENCE_SCREEN_WIDTH * 15U + 99U) / 100U)
#define MAX_MOUSE_DELTA (MIN_MOUSE_DELTA * 2U)

/* Boot-keyboard modifier bits. */
#define KEY_MOD_LEFT_CTRL 0x01
#define KEY_MOD_LEFT_ALT  0x04

/* HID keyboard usages for keys that do not insert printable characters. */
static const uint8_t non_text_keys[] = {
	HID_KEY_ESC,
	HID_KEY_TAB,
	HID_KEY_INSERT,
	HID_KEY_HOME,
	HID_KEY_PAGEUP,
	HID_KEY_DELETE,
	HID_KEY_END,
	HID_KEY_PAGEDOWN,
	HID_KEY_RIGHT,
	HID_KEY_LEFT,
	HID_KEY_DOWN,
	HID_KEY_UP,
	HID_KEY_F1,
	HID_KEY_F2,
	HID_KEY_F3,
	HID_KEY_F4,
	HID_KEY_F5,
	HID_KEY_F6,
	HID_KEY_F7,
	HID_KEY_F8,
	HID_KEY_F9,
	HID_KEY_F10,
	HID_KEY_F11,
	HID_KEY_F12,
};

static const uint8_t keyboard_report_desc[] = HID_KEYBOARD_REPORT_DESC();
static const uint8_t mouse_report_desc[] = HID_MOUSE_REPORT_DESC(2);
UDC_STATIC_BUF_DEFINE(keyboard_report, HID_KEYBOARD_REPORT_SIZE);
UDC_STATIC_BUF_DEFINE(mouse_report, HID_MOUSE_REPORT_SIZE);
K_SEM_DEFINE(keyboard_interface_ready, 0, 1);
K_SEM_DEFINE(mouse_interface_ready, 0, 1);
K_MUTEX_DEFINE(keyboard_report_mutex);
K_THREAD_STACK_DEFINE(mouse_thread_stack, MOUSE_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(keyboard_thread_stack, KEYBOARD_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(alt_tab_thread_stack, ALT_TAB_THREAD_STACK_SIZE);

static struct k_thread mouse_thread_data;
static struct k_thread keyboard_thread_data;
static struct k_thread alt_tab_thread_data;
static const struct device *keyboard_dev;
static const struct device *mouse_dev;
static uint32_t keyboard_idle_duration_ms;
static uint32_t mouse_idle_duration_ms;

static void keyboard_iface_ready(const struct device *dev, bool ready)
{
	LOG_INF("HID keyboard interface %s", ready ? "ready" : "not ready");
	if (ready) {
		k_sem_give(&keyboard_interface_ready);
	}
}

static int keyboard_get_report(const struct device *dev, uint8_t type,
			       uint8_t id, uint16_t len, uint8_t *buf)
{
	if (type != HID_REPORT_TYPE_INPUT || id != 0) {
		return -ENOTSUP;
	}

	len = MIN(len, HID_KEYBOARD_REPORT_SIZE);
	memcpy(buf, keyboard_report, len);
	return len;
}

static void keyboard_set_protocol(const struct device *dev, uint8_t protocol)
{
	LOG_INF("HID protocol: %s", protocol == HID_PROTOCOL_BOOT ? "boot" : "report");
}

static void keyboard_set_idle(const struct device *dev, uint8_t id,
			      uint32_t duration_ms)
{
	if (id == 0) {
		keyboard_idle_duration_ms = duration_ms;
	}
}

static void mouse_iface_ready(const struct device *dev, bool ready)
{
	LOG_INF("HID mouse interface %s", ready ? "ready" : "not ready");
	if (ready) {
		k_sem_give(&mouse_interface_ready);
	}
}

static int mouse_get_report(const struct device *dev, uint8_t type,
			    uint8_t id, uint16_t len, uint8_t *buf)
{
	if (type != HID_REPORT_TYPE_INPUT || id != 0) {
		return -ENOTSUP;
	}

	len = MIN(len, HID_MOUSE_REPORT_SIZE);
	memcpy(buf, mouse_report, len);
	return len;
}

static void mouse_set_protocol(const struct device *dev, uint8_t protocol)
{
	LOG_INF("Mouse HID protocol: %s",
		protocol == HID_PROTOCOL_BOOT ? "boot" : "report");
}

static void mouse_set_idle(const struct device *dev, uint8_t id,
			   uint32_t duration_ms)
{
	if (id == 0) {
		mouse_idle_duration_ms = duration_ms;
	}
}

static const struct hid_device_ops keyboard_ops = {
	.iface_ready = keyboard_iface_ready,
	.get_report = keyboard_get_report,
	.set_protocol = keyboard_set_protocol,
	.set_idle = keyboard_set_idle,
};

static const struct hid_device_ops mouse_ops = {
	.iface_ready = mouse_iface_ready,
	.get_report = mouse_get_report,
	.set_protocol = mouse_set_protocol,
	.set_idle = mouse_set_idle,
};

static void usb_message_cb(struct usbd_context *const usbd_ctx,
			   const struct usbd_msg *const msg)
{
	LOG_INF("USB device event: %s", usbd_msg_type_string(msg->type));

	if (usbd_can_detect_vbus(usbd_ctx)) {
		if (msg->type == USBD_MSG_VBUS_READY) {
			if (usbd_enable(usbd_ctx) != 0) {
				LOG_ERR("Could not enable USB device");
			}
		} else if (msg->type == USBD_MSG_VBUS_REMOVED) {
			if (usbd_disable(usbd_ctx) != 0) {
				LOG_ERR("Could not disable USB device");
			}
		}
	}
}

static uint32_t random_between(uint32_t min, uint32_t max)
{
	return min + (sys_rand32_get() % (max - min + 1U));
}

static void wait_random_interval(void)
{
	k_sleep(K_SECONDS(random_between(ACTION_INTERVAL_MIN_SECONDS,
					 ACTION_INTERVAL_MAX_SECONDS)));
}

static int send_keyboard_report(uint8_t modifiers, uint8_t key)
{
	int ret;

	k_mutex_lock(&keyboard_report_mutex, K_FOREVER);
	hid_keyboard_report_set(keyboard_report, modifiers, key);
	ret = hid_device_submit_report(keyboard_dev, HID_KEYBOARD_REPORT_SIZE,
				       keyboard_report);
	if (ret == 0) {
		k_msleep(60);
		hid_keyboard_report_set(keyboard_report, 0, 0);
		ret = hid_device_submit_report(keyboard_dev, HID_KEYBOARD_REPORT_SIZE,
					       keyboard_report);
	}
	k_mutex_unlock(&keyboard_report_mutex);

	return ret;
}

static int send_alt_tab_sequence(uint8_t tab_count)
{
	int ret = 0;

	k_mutex_lock(&keyboard_report_mutex, K_FOREVER);
	/* Hold Alt while cycling through the requested number of windows. */
	hid_keyboard_report_set(keyboard_report, KEY_MOD_LEFT_ALT, 0);
	ret = hid_device_submit_report(keyboard_dev, HID_KEYBOARD_REPORT_SIZE,
				       keyboard_report);
	if (ret == 0) {
		k_msleep(60);
	}

	for (uint8_t i = 0; ret == 0 && i < tab_count; i++) {
		hid_keyboard_report_set(keyboard_report, KEY_MOD_LEFT_ALT, HID_KEY_TAB);
		ret = hid_device_submit_report(keyboard_dev, HID_KEYBOARD_REPORT_SIZE,
					       keyboard_report);
		if (ret != 0) {
			break;
		}
		k_msleep(60);

		/* Release Tab but keep Alt held for the next cycle. */
		hid_keyboard_report_set(keyboard_report, KEY_MOD_LEFT_ALT, 0);
		ret = hid_device_submit_report(keyboard_dev, HID_KEYBOARD_REPORT_SIZE,
					       keyboard_report);
		if (ret == 0) {
			k_msleep(60);
		}
	}

	/* Always release every key/modifier, including when a submit fails. */
	hid_keyboard_report_set(keyboard_report, 0, 0);
	int release_ret = hid_device_submit_report(keyboard_dev,
						   HID_KEYBOARD_REPORT_SIZE,
						   keyboard_report);
	if (ret == 0) {
		ret = release_ret;
	}
	k_mutex_unlock(&keyboard_report_mutex);

	return ret;
}

static int send_mouse_delta(int32_t delta_x)
{
	int ret = 0;
	int32_t remaining = delta_x;

	while (remaining != 0) {
		int8_t chunk = (int8_t)CLAMP(remaining, -127, 127);

		hid_mouse_report_set(mouse_report, 0, chunk, 0, 0);
		ret = hid_device_submit_report(mouse_dev, HID_MOUSE_REPORT_SIZE,
					       mouse_report);
		if (ret != 0) {
			break;
		}
		remaining -= chunk;
		k_msleep(8);
	}

	/* A zero report ends the relative movement without pressing buttons. */
	hid_mouse_report_set(mouse_report, 0, 0, 0, 0);
	int release_ret = hid_device_submit_report(mouse_dev, HID_MOUSE_REPORT_SIZE,
						   mouse_report);
	if (ret == 0) {
		ret = release_ret;
	}

	return ret;
}

static void mouse_worker(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	while (true) {
		/* At the default 1920-unit reference width, the minimum is 288. */
		uint32_t magnitude = random_between(MIN_MOUSE_DELTA, MAX_MOUSE_DELTA);
		int32_t delta_x = (sys_rand32_get() & 1U) ? (int32_t)magnitude :
							     -(int32_t)magnitude;
		int ret;

		wait_random_interval();
		ret = send_mouse_delta(delta_x);
		if (ret != 0) {
			LOG_WRN("Mouse report failed: %d", ret);
		}
	}
}

static void keyboard_worker(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	while (true) {
		uint32_t choice;
		uint8_t modifiers = 0;
		uint8_t key = 0;
		int ret;

		wait_random_interval();
		choice = random_between(0, ARRAY_SIZE(non_text_keys) + 1U);
		if (choice < ARRAY_SIZE(non_text_keys)) {
			key = non_text_keys[choice];
		} else if (choice == ARRAY_SIZE(non_text_keys)) {
			modifiers = KEY_MOD_LEFT_CTRL;
		} else {
			modifiers = KEY_MOD_LEFT_ALT;
		}

		ret = send_keyboard_report(modifiers, key);
		if (ret != 0) {
			LOG_WRN("Keyboard report failed: %d", ret);
		}
	}
}

static void alt_tab_worker(void *arg1, void *arg2, void *arg3)
{
	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	while (true) {
		uint8_t tab_count;
		int ret;

		wait_random_interval();
		tab_count = (uint8_t)random_between(1, 7);
		ret = send_alt_tab_sequence(tab_count);
		if (ret != 0) {
			LOG_WRN("Alt+Tab sequence failed: %d", ret);
		} else {
			LOG_INF("Sent Alt+Tab sequence (%u tabs)", tab_count);
		}
	}
}

int main(void)
{
	struct usbd_context *usb;
	int ret;

	keyboard_dev = DEVICE_DT_GET(DT_NODELABEL(hid_keyboard));
	mouse_dev = DEVICE_DT_GET(DT_NODELABEL(hid_mouse));
	if (!device_is_ready(keyboard_dev) || !device_is_ready(mouse_dev)) {
		LOG_ERR("Keyboard or mouse HID device is not ready");
		return -ENODEV;
	}

	ret = hid_device_register(keyboard_dev, keyboard_report_desc,
				  sizeof(keyboard_report_desc), &keyboard_ops);
	if (ret != 0) {
		LOG_ERR("Could not register HID keyboard: %d", ret);
		return ret;
	}

	ret = hid_device_register(mouse_dev, mouse_report_desc,
				  sizeof(mouse_report_desc), &mouse_ops);
	if (ret != 0) {
		LOG_ERR("Could not register HID mouse: %d", ret);
		return ret;
	}

	usb = sample_usbd_init_device(usb_message_cb);
	if (usb == NULL) {
		LOG_ERR("Could not initialize USB device stack");
		return -ENODEV;
	}

	if (!usbd_can_detect_vbus(usb)) {
		ret = usbd_enable(usb);
		if (ret != 0) {
			LOG_ERR("Could not enable USB device: %d", ret);
			return ret;
		}
	}

	LOG_INF("USB HID random input generator started");
	k_sem_take(&keyboard_interface_ready, K_FOREVER);
	k_sem_take(&mouse_interface_ready, K_FOREVER);

	k_thread_create(&mouse_thread_data, mouse_thread_stack,
			K_THREAD_STACK_SIZEOF(mouse_thread_stack), mouse_worker,
			NULL, NULL, NULL, THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&mouse_thread_data, "random_mouse");
	k_thread_create(&keyboard_thread_data, keyboard_thread_stack,
			K_THREAD_STACK_SIZEOF(keyboard_thread_stack), keyboard_worker,
			NULL, NULL, NULL, THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&keyboard_thread_data, "random_keys");
	k_thread_create(&alt_tab_thread_data, alt_tab_thread_stack,
			K_THREAD_STACK_SIZEOF(alt_tab_thread_stack), alt_tab_worker,
			NULL, NULL, NULL, THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&alt_tab_thread_data, "random_alt_tab");

	return 0;
}
